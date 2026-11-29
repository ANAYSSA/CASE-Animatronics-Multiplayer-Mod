package main

import (
	"net"
	"runtime"
	"sort"
	"strconv"
	"strings"
	"time"
)

const discoveryPort = 47773
const query = "CASECOOP/1?"
const announcement = "CASECOOP/1!"

func localAddresses() []string {
	out := []string{}
	as, _ := net.InterfaceAddrs()
	for _, a := range as {
		ip, _, e := net.ParseCIDR(a.String())
		if e == nil && ip.To4() != nil && !ip.IsLoopback() {
			out = append(out, ip.String())
		}
	}
	sort.Strings(out)
	return out
}
func (s *session) reportLocked(r roomInfo) bool {
	ip := net.ParseIP(r.Address)
	if ip == nil || ip.To4() == nil || !validName(r.Name, 48) || r.Port < 1 || r.Port > 65535 || r.Players < 0 {
		return false
	}
	r.Address = ip.String()
	k := net.JoinHostPort(r.Address, strconv.Itoa(r.Port))
	if prior, ok := s.rooms[k]; !ok || prior != r {
		s.rooms[k] = r
		s.changed = true
	}
	return true
}
func (s *session) advertiseLocked() {
	if runtime.GOOS == "ios" {
		return
	}
	c, e := net.ListenUDP("udp4", &net.UDPAddr{Port: discoveryPort})
	if e != nil {
		return
	}
	s.responder = c
	epoch := s.epoch
	go func() {
		var b [513]byte
		for {
			n, src, e := c.ReadFromUDP(b[:])
			if e != nil {
				return
			}
			if string(b[:n]) != query {
				continue
			}
			s.mu.Lock()
			if s.epoch != epoch {
				s.mu.Unlock()
				return
			}
			count := 0
			for _, m := range s.players {
				if m.Online {
					count++
				}
			}
			reply := strings.Join([]string{announcement, strconv.Itoa(s.port), s.room, strconv.Itoa(count), flag(s.started), flag(s.locked)}, "\x00")
			s.mu.Unlock()
			c.WriteToUDP([]byte(reply), src)
		}
	}()
}
func (s *session) discoverLocked() {
	now := time.Now()
	if !now.Before(s.scanUntil) {
		s.rooms = make(map[string]roomInfo)
		s.scanUntil = now.Add(8 * time.Second)
		s.changed = true
	}
	if runtime.GOOS == "ios" {
		return
	}
	s.scan++
	scan := s.scan
	if s.browser != nil {
		s.browser.Close()
		s.browser = nil
	}
	c, e := net.ListenUDP("udp4", &net.UDPAddr{})
	if e != nil {
		return
	}
	s.browser = c
	go func() {
		defer c.Close()
		buf := make([]byte, 513)
		for j := 0; j < 4; j++ {
			for _, ip := range []net.IP{net.IPv4bcast, net.IPv4(127, 0, 0, 1)} {
				c.WriteToUDP([]byte(query), &net.UDPAddr{IP: ip, Port: discoveryPort})
			}
			c.SetReadDeadline(time.Now().Add(750 * time.Millisecond))
			for {
				n, src, e := c.ReadFromUDP(buf)
				if e != nil {
					if ne, ok := e.(net.Error); ok && ne.Timeout() {
						break
					}
					return
				}
				if n > 512 {
					continue
				}
				f := strings.Split(string(buf[:n]), "\x00")
				if len(f) != 6 || f[0] != announcement || !isFlag(f[4]) || !isFlag(f[5]) {
					continue
				}
				port, e1 := strconv.Atoi(f[1])
				count, e2 := strconv.Atoi(f[3])
				if e1 != nil || e2 != nil {
					continue
				}
				s.mu.Lock()
				if scan != s.scan {
					s.mu.Unlock()
					return
				}
				s.reportLocked(roomInfo{src.IP.String(), port, f[2], count, f[4] == "1", f[5] == "1"})
				s.mu.Unlock()
			}
		}
	}()
}
