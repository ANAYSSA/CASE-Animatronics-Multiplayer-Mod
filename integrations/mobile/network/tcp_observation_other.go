//go:build !cgo || (!darwin && !linux)

package main

import "net"

func tcpRetransmissions(net.Conn) (uint64, bool) { return 0, false }
