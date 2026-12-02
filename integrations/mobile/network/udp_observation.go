package main

import (
	"bytes"
	"crypto/rand"
	"encoding/binary"
	"encoding/hex"
	"net"
	"strconv"
	"strings"
	"sync"
	"time"
)

// This opt-in travels as an ordinary, harmless input for legacy game builds.
const udpCapability = `{"op":"udp-probes-v1"}`
const (
	udpRequest    byte = 1
	udpEcho       byte = 2
	udpPacketSize      = 24
	udpTimeout         = 3 * time.Second
	udpInterval        = time.Second
)

type udpSample struct {
	sequence uint32
	at       time.Time
	acked    bool
}
type udpWindow [32]udpSample

func (w *udpWindow) sent(seq uint32, now time.Time) {
	w[seq%uint32(len(w))] = udpSample{sequence: seq, at: now}
}
func (w *udpWindow) ack(seq uint32, now time.Time) {
	s := &w[seq%uint32(len(w))]
	if s.sequence == seq && !s.at.IsZero() && now.Sub(s.at) <= udpTimeout {
		s.acked = true
	}
}
func (w *udpWindow) sample(now time.Time) (sent, acked int) {
	for _, s := range w {
		age := now.Sub(s.at)
		if s.at.IsZero() || age < udpTimeout || age > time.Duration(len(w))*udpInterval {
			continue
		}
		sent++
		if s.acked {
			acked++
		}
	}
	return
}

type udpMonitor struct {
	token       [16]byte
	expectedIP  net.IP
	dest        *net.UDPAddr
	lastRequest uint32
	lastEcho    time.Time
	mu          sync.Mutex
	window      udpWindow
	finished    chan struct{}
}

func (m *udpMonitor) packet(kind byte, seq uint32) []byte {
	var b [udpPacketSize]byte
	copy(b[:3], "CU1")
	b[3] = kind
	copy(b[4:20], m.token[:])
	binary.BigEndian.PutUint32(b[20:], seq)
	return b[:]
}

// Only the reader goroutine manages the UDP endpoint and the echo rate.
// The first valid request pins a host-side guest port to its authenticated TCP IP.
func (m *udpMonitor) receive(b []byte, from *net.UDPAddr, now time.Time) uint32 {
	if len(b) != udpPacketSize || from.Port < 1024 || string(b[:3]) != "CU1" || !bytes.Equal(b[4:20], m.token[:]) || !from.IP.Equal(m.expectedIP) || (m.dest != nil && from.Port != m.dest.Port) {
		return 0
	}
	seq := binary.BigEndian.Uint32(b[20:])
	if seq == 0 {
		return 0
	}
	switch b[3] {
	case udpRequest:
		if seq <= m.lastRequest || now.Sub(m.lastEcho) < udpInterval/2 {
			return 0
		}
		if m.dest == nil {
			m.dest = from
		}
		m.lastRequest, m.lastEcho = seq, now
		return seq
	case udpEcho:
		if m.dest != nil {
			m.mu.Lock()
			m.window.ack(seq, now)
			m.mu.Unlock()
		}
	}
	return 0
}

func (m *udpMonitor) run(socket *net.UDPConn, done <-chan struct{}) {
	defer close(m.finished)
	defer socket.Close()
	var b [udpPacketSize + 1]byte
	var seq uint32
	next := time.Now()
	for {
		select {
		case <-done:
			return
		default:
		}
		now := time.Now()
		if !now.Before(next) {
			next = now.Add(udpInterval)
			if m.dest != nil {
				seq++
				if seq == 0 {
					return
				}
				if _, err := socket.WriteToUDP(m.packet(udpRequest, seq), m.dest); err == nil {
					m.mu.Lock()
					m.window.sent(seq, now)
					m.mu.Unlock()
				}
			}
			socket.SetReadDeadline(next)
		}
		n, from, err := socket.ReadFromUDP(b[:])
		if err != nil {
			if e, ok := err.(net.Error); ok && e.Timeout() {
				continue
			}
			return
		}
		if reply := m.receive(b[:n], from, time.Now()); reply != 0 {
			socket.WriteToUDP(m.packet(udpEcho, reply), from)
		}
	}
}

func (p *peer) startUDP(offer string, host bool) {
	if p.udpAttempted || !p.extended.Load() {
		return
	}
	p.udpAttempted = true
	remote, rok := p.conn.RemoteAddr().(*net.TCPAddr)
	local, lok := p.conn.LocalAddr().(*net.TCPAddr)
	if !rok || !lok || remote.IP.To4() == nil || local.IP.To4() == nil {
		return
	}
	m := &udpMonitor{expectedIP: remote.IP, finished: make(chan struct{})}
	if host {
		if _, err := rand.Read(m.token[:]); err != nil {
			return
		}
	} else {
		portText, tok, ok := strings.Cut(offer, "/")
		port, err := strconv.Atoi(portText)
		if !ok || len(tok) != 32 || err != nil || port < 1024 || port > 65535 {
			return
		}
		if _, err = hex.Decode(m.token[:], []byte(tok)); err != nil {
			return
		}
		m.dest = &net.UDPAddr{IP: remote.IP, Port: port}
	}
	socket, err := net.ListenUDP("udp4", &net.UDPAddr{IP: local.IP})
	if err != nil {
		return
	}
	p.udp = m
	if host {
		p.queue(packet(udpOffer, strconv.Itoa(socket.LocalAddr().(*net.UDPAddr).Port)+"/"+hex.EncodeToString(m.token[:])))
	}
	go m.run(socket, p.done)
}

func (p *peer) udpCounts(now time.Time) (int, int) {
	if p.udp == nil {
		return 0, 0
	}
	p.udp.mu.Lock()
	defer p.udp.mu.Unlock()
	return p.udp.window.sample(now)
}
func udpLoss(sent, acked int) *float64 {
	if sent == 0 {
		return nil
	}
	v := 100 * float64(sent-acked) / float64(sent)
	return &v
}
