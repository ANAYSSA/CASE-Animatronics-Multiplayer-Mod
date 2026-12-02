package main

import (
	"net"
	"strings"
	"testing"
	"time"
)

func TestDamagedDeltaWaitsForFullSnapshot(t *testing.T) {
	client := newSession()
	left, right := net.Pipe()
	defer left.Close()
	defer right.Close()
	p := newPeer(left)
	p.extended.Store(true)
	client.started = true
	client.connected = true
	a := strings.Repeat("closed doors, corridor, animatronics;", 256)
	if !client.receiveHostLocked(world, a) {
		t.Fatal("initial full snapshot")
	}
	if !client.receiveDeltaLocked(p, "damaged") || client.hasWorld || client.worldEvent {
		t.Fatal("wanted recoverable missing baseline")
	}
	if !client.receiveHostLocked(world, a+"correct") || !client.hasWorld || client.latest != a+"correct" {
		t.Fatal("failed to recover on full snapshot")
	}
	t0 := time.Unix(1, 0)
	if !requiresFullWorld(time.Time{}, t0) || requiresFullWorld(t0, t0.Add(time.Second)) || !requiresFullWorld(t0, t0.Add(5*time.Second)) {
		t.Fatal("periodic full baseline")
	}
}
