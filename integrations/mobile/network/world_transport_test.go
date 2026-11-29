package main

import (
	"bytes"
	"encoding/json"
	"net"
	"os"
	"strings"
	"testing"
	"time"
)

func TestDeltaWorld(t *testing.T) {
	base := []byte(strings.Repeat("static corridor, locked door, room properties", 128))
	next := append([]byte("actor moved: "), base...)
	next = append(next, []byte(" next objective")...)
	delta := encodeWorldDelta(base, next)
	if len(delta) == 0 || len(delta) >= len(next)/4 {
		t.Fatal("expected a sparse on-wire update", len(delta))
	}
	got, err := decodeWorldDelta(base, delta)
	if err != nil || !bytes.Equal(got, next) {
		t.Fatal("round trip", err)
	}
	if _, err := decodeWorldDelta([]byte("stale"), delta); err == nil {
		t.Fatal("accepted stale baseline")
	}
	if _, err := decodeWorldDelta(base, delta[:len(delta)-1]); err == nil {
		t.Fatal("accepted incomplete update")
	}
}
func TestMetricsAndWorldReplay(t *testing.T) {
	host, guest := newSession(), newSession()
	defer func() {
		for _, s := range []*session{host, guest} {
			s.mu.Lock()
			s.resetLocked()
			s.mu.Unlock()
		}
	}()
	op := func(s *session, r request) snapshot {
		v := s.call(r)
		if !v.OK {
			t.Fatal(v.Error)
		}
		return *v.State
	}
	until := func(f func() bool) {
		t.Helper()
		end := time.Now().Add(4 * time.Second)
		for !f() {
			if time.Now().After(end) {
				t.Fatal("session timed out")
			}
			time.Sleep(time.Millisecond * 3)
		}
	}
	port := 0
	st := op(host, request{Op: "host", Name: "H", Room: "R", Port: &port})
	op(guest, request{Op: "join", Name: "G", Address: net.IPv4(127, 0, 0, 1).String(), Port: &st.Port})
	until(func() bool { return op(guest, request{Op: "state"}).Connected })
	op(host, request{Op: "start"})
	until(func() bool { return op(guest, request{Op: "state"}).Started })
	op(guest, request{Op: "enableMetrics"})
	until(func() bool { return guest.call(request{Op: "metrics"}).Metrics.RTTSamples > 0 })
	body := strings.Repeat("abcdefghij", 800)
	op(host, request{Op: "world", Data: body})
	until(func() bool { return *op(guest, request{Op: "state"}).LatestWorld == body })
	changed := "different" + body + "changed"
	op(host, request{Op: "world", Data: changed})
	until(func() bool { return *op(guest, request{Op: "state"}).LatestWorld == changed })
	until(func() bool {
		p := guest.call(request{Op: "metrics"}).Metrics
		return p != nil && p.DeltaFrames > 0 && p.RTTSamples > 0
	})
	m := guest.call(request{Op: "metrics"}).Metrics
	if m.RxBytes == 0 || m.RxMessages < 2 || m.TxBytes == 0 {
		t.Fatal("missing counters", m)
	}
	wire, _ := json.Marshal(m)
	if !bytes.Contains(wire, []byte(`"packetLoss":null`)) {
		t.Fatal("TCP packet loss must be unknown")
	}
	op(guest, request{Op: "reconnect"})
	until(func() bool {
		return op(guest, request{Op: "state"}).Started && *op(guest, request{Op: "state"}).LatestWorld == changed
	})

	// The gameplay bridge supplies a membership fence. Reclaim the same seat so
	// quickly that the Unity host has not drained a single event in between.
	before := op(host, request{Op: "state"})
	op(host, request{Op: "world", Data: "prior seat placement", Membership: &before.Membership})
	until(func() bool { return *op(guest, request{Op: "state"}).LatestWorld == "prior seat placement" })
	op(guest, request{Op: "command", Data: "old socket trigger"})
	until(func() bool { host.mu.Lock(); defer host.mu.Unlock(); return len(host.events) > 0 })
	previousGuest := op(guest, request{Op: "state"})
	op(guest, request{Op: "reconnect"})
	until(func() bool { return op(guest, request{Op: "state"}).Started })
	resumed := op(guest, request{Op: "state"})
	replacement := op(host, request{Op: "state"})
	if resumed.LocalID != previousGuest.LocalID || resumed.Connection == previousGuest.Connection ||
		replacement.Players[1].Connection == before.Players[1].Connection ||
		replacement.Membership == before.Membership || *resumed.LatestWorld != "" {
		t.Fatal("new socket resumed obsolete state or changed identity", resumed, replacement)
	}
	op(guest, request{Op: "command", Data: "fresh socket pose"})
	until(func() bool {
		for {
			e, ok := host.next()
			if !ok {
				return false
			}
			if e.Kind == "command" {
				if e.Data != "fresh socket pose" || e.Connection != replacement.Players[1].Connection {
					t.Fatalf("invalid gameplay input %+v", e)
				}
				return true
			}
		}
	})
	if host.call(request{Op: "world", Data: "past seat", Membership: &before.Membership}).OK {
		t.Fatal("accepted overdue world")
	}
	op(host, request{Op: "world", Data: "new seat placement", Membership: &replacement.Membership})
	until(func() bool { return *op(guest, request{Op: "state"}).LatestWorld == "new seat placement" })
}

// Replacing an authenticated socket must invalidate commands and snapshots created
// before the Unity thread sees the newly connected seat.
func TestReplacedConnectionFences(t *testing.T) {
	s := newSession()
	s.changed = false
	s.players["seat"] = person{ID: "seat", Name: "guest", Online: true, Connection: 7}
	if !s.addInput("seat", "old pose") {
		t.Fatal("input rejected")
	}
	s.players["seat"] = person{ID: "seat", Name: "guest", Online: true, Connection: 9}
	if !s.addInput("seat", "fresh pose") {
		t.Fatal("input rejected")
	}
	e, ok := s.next()
	if !ok || e.Data != "fresh pose" || e.Connection != 9 {
		t.Fatal("stale input delivered", e)
	}
	if _, ok = s.next(); ok || s.eventBytes != 0 {
		t.Fatal("queue accounting")
	}
	if !s.addInput("seat", "after disconnect") {
		t.Fatal("input rejected")
	}
	m := s.players["seat"]
	m.Online = false
	s.players["seat"] = m
	if _, ok = s.next(); ok || s.eventBytes != 0 {
		t.Fatal("input outlived socket")
	}
	s.started = true
	l, err := net.Listen("tcp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	s.listener = l
	s.membership = 9
	old := uint64(7)
	if s.call(request{Op: "world", Data: "stale world", Membership: &old}).OK || s.hasWorld {
		t.Fatal("stale world published")
	}
	curr := uint64(9)
	if !s.call(request{Op: "world", Data: "current world", Membership: &curr}).OK || !s.canReplayWorld() {
		t.Fatal("current world unavailable")
	}
	s.membership++
	if s.canReplayWorld() {
		t.Fatal("replacement socket replayed an obsolete gameplay world")
	}
}

// Supply two captured canonical host payloads to measure the encoder without any
// Unity assets in the repository. This benchmark measures the build machine only.
func BenchmarkWorldDelta(b *testing.B) {
	basePath, nextPath := os.Getenv("CASE_BASE_WORLD"), os.Getenv("CASE_NEXT_WORLD")
	if basePath == "" || nextPath == "" {
		b.Skip("set CASE_BASE_WORLD and CASE_NEXT_WORLD")
	}
	base, err := os.ReadFile(basePath)
	if err != nil {
		b.Fatal(err)
	}
	next, err := os.ReadFile(nextPath)
	if err != nil {
		b.Fatal(err)
	}
	var got []byte
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		got = encodeWorldDelta(base, next)
	}
	b.StopTimer()
	if len(got) == 0 {
		b.Fatal("no size improvement")
	}
	restored, err := decodeWorldDelta(base, got)
	if err != nil || !bytes.Equal(restored, next) {
		b.Fatal("reconstruction failed")
	}
	b.ReportMetric(float64(len(next)), "full-B")
	b.ReportMetric(float64(len(got)), "delta-B")
}
