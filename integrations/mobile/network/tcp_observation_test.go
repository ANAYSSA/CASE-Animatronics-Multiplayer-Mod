//go:build cgo && (darwin || linux)

package main

import (
	"io"
	"net"
	"testing"
)

func TestTCPRetransmissionsRequireLiveTCPSocket(t *testing.T) {
	listener, err := net.Listen("tcp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer listener.Close()
	client, err := net.Dial("tcp4", listener.Addr().String())
	if err != nil {
		t.Fatal(err)
	}
	defer client.Close()
	server, err := listener.Accept()
	if err != nil {
		t.Fatal(err)
	}
	if _, err = server.Write([]byte("test packet")); err != nil {
		t.Fatal(err)
	}
	if _, err = io.ReadFull(client, make([]byte, 11)); err != nil {
		t.Fatal(err)
	}
	if counters, ok := tcpCounters(server); !ok || !counters.hasSent || counters.sent == 0 {
		t.Fatalf("no segments measured after transfer: %+v", counters)
	}
	if _, ok := tcpCounters(server); !ok {
		t.Fatal("a connected socket must expose its kernel counter, including zero")
	}
	server.Close()
	if _, ok := tcpCounters(server); ok {
		t.Fatal("a closed socket cannot provide a loss measurement")
	}
}

func TestTCPRetryPercentRequiresMeasuredDenominator(t *testing.T) {
	for _, tc := range []struct {
		observation socketTCP
		percent     float64
		available   bool
	}{
		{socketTCP{sent: 0, retries: 0, hasSent: true}, 0, false},
		{socketTCP{sent: 130, retries: 3}, 0, false},
		{socketTCP{sent: 50, retries: 51, hasSent: true}, 0, false},
		{socketTCP{sent: 50, retries: 0, hasSent: true}, 0, true},
		{socketTCP{sent: 400, retries: 5, hasSent: true}, 1.25, true},
	} {
		value := tc.observation.percent()
		if (value != nil) != tc.available || value != nil && *value != tc.percent {
			t.Fatalf("wrong percentage for %+v: %v", tc.observation, value)
		}
	}
}
