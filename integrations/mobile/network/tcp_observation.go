//go:build cgo && (darwin || linux)

package main

/*
#include <stdint.h>
#include <stddef.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

static int case_tcp_retransmissions(int fd, uint64_t *value) {
#ifdef __APPLE__
    struct tcp_connection_info info = {0};
    const int option = TCP_CONNECTION_INFO;
    const size_t required = offsetof(struct tcp_connection_info, tcpi_txretransmitpackets)
                          + sizeof(info.tcpi_txretransmitpackets);
#else
    struct tcp_info info = {0};
    const int option = TCP_INFO;
    const size_t required = offsetof(struct tcp_info, tcpi_total_retrans)
                          + sizeof(info.tcpi_total_retrans);
#endif
    socklen_t size = sizeof(info);
    if (getsockopt(fd, IPPROTO_TCP, option, &info, &size) != 0 || size < required) return 0;
#ifdef __APPLE__
    *value = info.tcpi_txretransmitpackets;
#else
    *value = info.tcpi_total_retrans;
#endif
    return 1;
}
*/
import "C"

import "net"

func tcpRetransmissions(conn net.Conn) (uint64, bool) {
	tcp, ok := conn.(*net.TCPConn)
	if !ok {
		return 0, false
	}
	raw, err := tcp.SyscallConn()
	if err != nil {
		return 0, false
	}
	var value C.uint64_t
	var available bool
	err = raw.Control(func(fd uintptr) {
		available = C.case_tcp_retransmissions(C.int(fd), &value) != 0
	})
	return uint64(value), err == nil && available
}
