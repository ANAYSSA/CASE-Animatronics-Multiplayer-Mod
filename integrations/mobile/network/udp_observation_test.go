package main

import (
	"net"
	"testing"
	"time"
)

func TestUDPProbeWindowCountsRepliesOnceAndClosesDeadlines(t *testing.T) {
	var w udpWindow
	now := time.Now()
	w.sent(1, now)
	w.sent(2, now.Add(time.Second))
	w.ack(2, now.Add(time.Second))
	w.ack(2, now.Add(2*time.Second))
	if s, a := w.sample(now); s != 0 || a != 0 {
		t.Fatal("premature", s, a)
	}
	if s, a := w.sample(now.Add(4 * time.Second)); s != 2 || a != 1 {
		t.Fatal("did not measure a dropped probe", s, a)
	}
	w.ack(1, now.Add(5*time.Second))
	if s, a := w.sample(now.Add(6 * time.Second)); s != 2 || a != 1 {
		t.Fatal("late echoes changed the result", s, a)
	}
	if s, a := w.sample(now.Add(time.Minute)); s != 0 || a != 0 {
		t.Fatal("expired samples", s, a)
	}
}

func TestUDPProbeRejectsWrongPeerReplayAndOversize(t *testing.T) {
	var token [16]byte
	token[0] = 99
	ip := net.ParseIP("127.0.0.1")
	m := udpMonitor{token: token, expectedIP: ip}
	a := net.UDPAddr{IP: ip, Port: 32222}
	other := net.UDPAddr{IP: net.ParseIP("127.0.0.2"), Port: a.Port}
	now := time.Now()
	pkt := m.packet(udpRequest, 1)
	if m.receive(pkt, &other, now) != 0 {
		t.Fatal("wrong IP")
	}
	if m.receive(append(pkt, 0), &a, now) != 0 {
		t.Fatal("oversized")
	}
	bad := append([]byte{}, pkt...)
	bad[7]++
	if m.receive(bad, &a, now) != 0 {
		t.Fatal("wrong token")
	}
	if m.receive(pkt, &a, now) != 1 || m.receive(pkt, &a, now.Add(time.Second)) != 0 {
		t.Fatal("valid request or replay")
	}
	if m.receive(m.packet(udpRequest, 2), &a, now.Add(time.Millisecond)) != 0 {
		t.Fatal("rate")
	}
	other.IP = ip
	other.Port = a.Port + 1
	if m.receive(m.packet(udpRequest, 3), &other, now.Add(2*time.Second)) != 0 {
		t.Fatal("changed port")
	}
	if m.receive(m.packet(udpEcho, 1), &a, now) != 0 {
		t.Fatal("reflected echo")
	}
}

func TestUDPProbesMeasureBothDirectionsAndStopWithTCP(t *testing.T) {
	host, guest := newSession(), newSession()
	defer host.call(request{Op: "leave"})
	defer guest.call(request{Op: "leave"})
	port := 0
	room := host.call(request{Op: "host", Name: "A", Room: "R", Port: &port})
	if !room.OK {
		t.Fatal(room.Error)
	}
	if res := guest.call(request{Op: "join", Name: "B", Address: "127.0.0.1", Port: &room.State.Port}); !res.OK {
		t.Fatal(res.Error)
	}
	wait := func(f func() bool) {
		t.Helper()
		end := time.Now().Add(8 * time.Second)
		for !f() {
			if time.Now().After(end) {
				t.Fatal("timed out")
			}
			time.Sleep(10 * time.Millisecond)
		}
	}
	wait(func() bool { return guest.call(request{Op: "state"}).State.Connected })
	host.call(request{Op: "start"})
	wait(func() bool { return guest.call(request{Op: "state"}).State.Started })
	if m := guest.call(request{Op: "metrics"}).Metrics; m.UDPLoss != nil {
		t.Fatal("unnegotiated loss")
	}
	guest.call(request{Op: "enableMetrics"})
	wait(func() bool {
		for _, s := range []*session{host, guest} {
			m := s.call(request{Op: "metrics"}).Metrics
			if m.UDPLoss == nil || m.UDPProbes == 0 || *m.UDPLoss != 0 {
				return false
			}
		}
		return true
	})
	var stopped []<-chan struct{}
	for _, s := range []*session{host, guest} {
		s.mu.Lock()
		for p := range s.clients {
			stopped = append(stopped, p.udp.finished)
		}
		s.mu.Unlock()
	}
	guest.call(request{Op: "leave"})
	for _, ch := range stopped {
		select {
		case <-ch:
		case <-time.After(2 * time.Second):
			t.Fatal("UDP socket outlived TCP")
		}
	}
}

// An actual UDP receiver drops every second echo. The denominator is mature
// datagrams sent on the socket, independent of the active TCP game stream.
func TestUDPLossOnControlledDatagrams(t *testing.T) {
	loop := net.IPv4(127, 0, 0, 1)
	sink, err := net.ListenUDP("udp4", &net.UDPAddr{IP: loop})
	if err != nil {
		t.Fatal(err)
	}
	defer sink.Close()
	sender, err := net.ListenUDP("udp4", &net.UDPAddr{IP: loop})
	if err != nil {
		t.Fatal(err)
	}
	m := &udpMonitor{expectedIP: loop, dest: sink.LocalAddr().(*net.UDPAddr), finished: make(chan struct{})}
	done := make(chan struct{})
	go m.run(sender, done)
	defer func() { close(done); <-m.finished }()
	go func() {
		var buf [udpPacketSize]byte
		for {
			n, src, e := sink.ReadFromUDP(buf[:])
			if e != nil {
				return
			}
			if n == udpPacketSize && buf[3] == udpRequest && buf[udpPacketSize-1]%2 == 0 {
				buf[3] = udpEcho
				sink.WriteToUDP(buf[:], src)
			}
		}
	}()
	end := time.Now().Add(7 * time.Second)
	for time.Now().Before(end) {
		m.mu.Lock()
		s, a := m.window.sample(time.Now())
		m.mu.Unlock()
		if s == 2 && a == 1 && *udpLoss(s, a) == 50 {
			return
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatal("the controlled 1/2 packet drop was not observed")
}
