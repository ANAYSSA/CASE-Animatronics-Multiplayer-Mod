//go:build cgo && (darwin || linux)

package main

/*
#include <stdint.h>
#include <stddef.h>
#include <sys/socket.h>
#include <netinet/in.h>
#ifdef __APPLE__
#include <netinet/tcp.h>
#else
#include <linux/tcp.h>
#endif

static int case_tcp_counters(int fd, uint64_t *retry, uint64_t *sent) {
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
    *retry = info.tcpi_txretransmitpackets;
    *sent = info.tcpi_txpackets;
#else
    *retry = info.tcpi_total_retrans;
    if (size < offsetof(struct tcp_info, tcpi_segs_out) + sizeof(info.tcpi_segs_out)) return 1;
    *sent = info.tcpi_segs_out;
#endif
    return 2;
}
*/
import "C"

import "net"

func tcpCounters(conn net.Conn) (socketTCP, bool) {
	tcp, ok := conn.(*net.TCPConn)
	if !ok {
		return socketTCP{}, false
	}
	raw, err := tcp.SyscallConn()
	if err != nil {
		return socketTCP{}, false
	}
	var retry, sent C.uint64_t
	var fields C.int
	err = raw.Control(func(fd uintptr) {
		fields = C.case_tcp_counters(C.int(fd), &retry, &sent)
	})
	return socketTCP{retries: uint64(retry), sent: uint64(sent), hasSent: fields == 2}, err == nil && fields != 0
}
