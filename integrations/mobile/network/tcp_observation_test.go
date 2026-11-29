//go:build cgo && (darwin || linux)

package main

import (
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
	if _, ok := tcpRetransmissions(server); !ok {
		t.Fatal("a connected socket must expose its kernel counter, including zero")
	}
	server.Close()
	if _, ok := tcpRetransmissions(server); ok {
		t.Fatal("a closed socket cannot provide a loss measurement")
	}
}
