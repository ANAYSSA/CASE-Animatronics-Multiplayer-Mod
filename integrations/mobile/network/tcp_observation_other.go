//go:build !cgo || (!darwin && !linux)

package main

import "net"

func tcpCounters(net.Conn) (socketTCP, bool) { return socketTCP{}, false }
