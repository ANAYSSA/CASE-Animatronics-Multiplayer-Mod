package main

import (
	"testing"
	"time"
)

func TestRoomPanelAuthorityAndHistory(t *testing.T) {
	h, g := newSession(), newSession()
	defer func() {
		for _, s := range []*session{h, g} {
			s.mu.Lock()
			s.resetLocked()
			s.mu.Unlock()
		}
	}()
	port := 0
	a := h.call(request{Op: "host", Name: "Host", Room: "Station", Port: &port})
	if !a.OK {
		t.Fatal(a.Error)
	}
	if !g.call(request{Op: "join", Name: "Guest", Address: "127.0.0.1", Port: &a.State.Port}).OK {
		t.Fatal("join")
	}
	wait := func(f func() bool) {
		t.Helper()
		until := time.Now().Add(4 * time.Second)
		for !f() {
			if time.Now().After(until) {
				t.Fatal("condition timed out")
			}
			time.Sleep(5 * time.Millisecond)
		}
	}
	wait(func() bool { return g.call(request{Op: "state"}).State.Connected })
	id := g.call(request{Op: "state"}).State.LocalID
	h.call(request{Op: "start"})
	wait(func() bool { return g.call(request{Op: "state"}).State.Started })
	sample := &roomSample{Story: 2, Actors: map[string]actorSummary{id: {Look: 2, Ready: true}}}
	for _, state := range []actorSummary{{Look: 2, Ready: true}, {Look: 2, Ready: true, Dead: true}, {Look: 2, Ready: true, Dead: true}, {Look: 2, Ready: true, Pending: true}, {Look: 2, Ready: true}} {
		sample.Actors[id] = state
		h.call(request{Op: "world", Data: "{}", PanelSample: sample})
	}
	fps, tick := 46.5, 9.8
	g.call(request{Op: "localPanelMetrics", FPS: &fps, TickHz: &tick})
	if r := g.call(request{Op: "panel"}); r.FPS == nil || *r.FPS != fps || r.TickHz == nil || *r.TickHz != tick || r.Metrics == nil {
		t.Fatal("missing measured values on guest dashboard")
	}
	result := func(s *session) *roomView { return s.call(request{Op: "panel"}).Panel }
	var v *roomView
	wait(func() bool { v = result(g); return v != nil && len(v.Players) == 2 })
	if v.Players[1].Deaths != 1 || v.Players[1].Look != 2 || v.Players[1].Status != "alive" || len(v.Events) < 4 || v.Protocol != 1 || v.HostAddress != "127.0.0.1" {
		t.Fatalf("guest panel %+v", v)
	}
	if v.PacketLoss != nil || v.Differences != 1 || v.Port != a.State.Port {
		t.Fatalf("unmeasured packet loss, objective mismatch or room address reported incorrectly: %+v", v)
	}
	if g.call(request{Op: "kick", Player: "host"}).OK || h.call(request{Op: "kick", Player: "host"}).OK {
		t.Fatal("invalid kick")
	}
	if !h.call(request{Op: "kick", Player: id}).OK {
		t.Fatal("host kick")
	}
	wait(func() bool { return !g.call(request{Op: "state"}).State.Connected })
	if g.call(request{Op: "state"}).State.Status != "Ведущий исключил вас из этой комнаты" {
		t.Fatal("kicked guest did not receive the reason")
	}
	if !g.call(request{Op: "reconnect"}).OK {
		t.Fatal("reconnect attempt")
	}
	wait(func() bool { r := g.call(request{Op: "state"}).State; return !r.Connecting })
	if g.call(request{Op: "state"}).State.Connected {
		t.Fatal("kick rejoined same room")
	}
}

func TestFourPlayerPanelKeepsIndependentLifeCounts(t *testing.T) {
	host := newSession()
	zero := 0
	started := host.call(request{Op: "host", Name: "Host", Room: "Station", Port: &zero})
	if !started.OK {
		t.Fatal(started.Error)
	}
	clients := []*session{host}
	t.Cleanup(func() {
		for _, s := range clients {
			s.mu.Lock()
			s.resetLocked()
			s.mu.Unlock()
		}
	})
	for _, name := range []string{"Guest A", "Guest B", "Guest C"} {
		g := newSession()
		clients = append(clients, g)
		if !g.call(request{Op: "join", Name: name, Address: "127.0.0.1", Port: &started.State.Port}).OK {
			t.Fatal(name)
		}
	}
	deadline := time.Now().Add(5 * time.Second)
	for len(host.call(request{Op: "state"}).State.Players) < 4 {
		if time.Now().After(deadline) {
			t.Fatal("four players never connected")
		}
		time.Sleep(5 * time.Millisecond)
	}
	host.call(request{Op: "start"})
	states := map[string]actorSummary{}
	for i, s := range clients {
		id := s.call(request{Op: "state"}).State.LocalID
		states[id] = actorSummary{Look: i, Ready: true, Story: 3}
	}
	host.call(request{Op: "world", Data: "{}", PanelSample: &roomSample{Story: 3, Actors: states}})
	id := clients[2].call(request{Op: "state"}).State.LocalID
	states[id] = actorSummary{Look: 2, Ready: true, Dead: true, Story: 3}
	host.call(request{Op: "world", Data: "{}", PanelSample: &roomSample{Story: 3, Actors: states}})
	for _, client := range clients {
		for {
			view := client.call(request{Op: "panel"}).Panel
			if view != nil && len(view.Players) == 4 {
				deaths := 0
				for _, p := range view.Players {
					deaths += p.Deaths
					if p.ID == id && (p.Deaths != 1 || p.Status != "dead" || p.Look != 2) {
						t.Fatal(p)
					}
				}
				if deaths != 1 || view.Differences != 0 {
					t.Fatalf("nonlocal status leaked: %+v", view)
				}
				break
			}
			if time.Now().After(deadline) {
				t.Fatal("participant never received roster")
			}
			time.Sleep(5 * time.Millisecond)
		}
	}
}
