package main

import (
	"encoding/binary"
	"math"
	"strconv"
	"time"
)

const capabilities = "CASECOOP/native:delta-v1,echo-v1"

type socketTCP struct {
	retries, sent uint64
	hasSent       bool
}

// TCP retries can include spurious retransmissions; the OS does not report IP loss here.
func (s socketTCP) percent() *float64 {
	if !s.hasSent || s.sent == 0 || s.retries > s.sent {
		return nil
	}
	percent := 100 * float64(s.retries) / float64(s.sent)
	return &percent
}

type metrics struct {
	RxBytes         uint64   `json:"rxBytes"`
	TxBytes         uint64   `json:"txBytes"`
	RxMessages      uint64   `json:"rxMessages"`
	TxMessages      uint64   `json:"txMessages"`
	DeltaFrames     uint64   `json:"deltaFrames"`
	Coalesced       uint64   `json:"coalescedSnapshots"`
	RTTMs           float64  `json:"rttMs"`
	JitterMs        float64  `json:"rttJitterMs"`
	RTTSamples      uint64   `json:"rttSamples"`
	UDPLoss         *float64 `json:"udpProbeLossPercent"`
	UDPProbes       int      `json:"udpProbes"`
	UDPReplies      int      `json:"udpReplies"`
	Loss            *float64 `json:"packetLoss"`
	Retransmissions *uint64  `json:"tcpRetransmissions"`
	TCPRetryPct     *float64 `json:"tcpRetryPercent"`
	SegmentsSent    *uint64  `json:"tcpSegmentsSent"`
	ObservedSockets int      `json:"tcpObservedSockets"`
}

func (p *peer) probe(now time.Time) {
	if !p.extended.Load() || now.Sub(p.lastProbe) < 2*time.Second {
		return
	}
	p.lastProbe = now
	p.pingToken++
	p.queue(packet(ping, strconv.FormatUint(p.pingToken, 10)))
}
func (p *peer) echo(kind byte, body string) bool {
	if !p.extended.Load() || len(body) > 20 {
		return false
	}
	token, err := strconv.ParseUint(body, 10, 64)
	if err != nil {
		return false
	}
	if kind == ping {
		p.queue(packet(pong, body))
		return true
	}
	if token == p.pingToken && !p.lastProbe.IsZero() && p.lastSample != token {
		rtt := float64(time.Since(p.lastProbe)) / float64(time.Millisecond)
		if p.samples > 0 {
			p.jitter += (math.Abs(rtt-p.rtt) - p.jitter) / 8
		}
		p.rtt = rtt
		p.samples++
		p.lastSample = token
	}
	return true
}
func (s *session) metricsLocked() *metrics {
	m := new(metrics)
	peersWithRTT := 0
	measured := socketTCP{}
	socketsWithTotal := 0
	for p := range s.clients {
		if p.id == "" {
			continue
		}
		now := time.Now()
		p.probe(now)
		sent, acked := p.udpCounts(now)
		m.UDPProbes += sent
		m.UDPReplies += acked
		m.RxBytes += p.rxBytes.Load()
		m.TxBytes += p.txBytes.Load()
		m.RxMessages += p.rxMessages.Load()
		m.TxMessages += p.txMessages.Load()
		m.DeltaFrames += p.deltas.Load()
		m.Coalesced += p.coalesced.Load()
		if counters, ok := tcpCounters(p.conn); ok {
			if m.Retransmissions == nil {
				m.Retransmissions = new(uint64)
			}
			*m.Retransmissions += counters.retries
			if counters.hasSent {
				socketsWithTotal++
				measured.retries += counters.retries
				measured.sent += counters.sent
			}
			m.ObservedSockets++
		}
		if p.samples > 0 {
			m.RTTMs += p.rtt
			m.JitterMs += p.jitter
			m.RTTSamples += p.samples
			peersWithRTT++
		}
	}
	m.UDPLoss = udpLoss(m.UDPProbes, m.UDPReplies)
	if socketsWithTotal > 0 && socketsWithTotal == m.ObservedSockets {
		measured.hasSent = true
		m.TCPRetryPct = measured.percent()
		m.SegmentsSent = &measured.sent
	}
	if peersWithRTT > 0 {
		m.RTTMs /= float64(peersWithRTT)
		m.JitterMs /= float64(peersWithRTT)
	}
	return m
}
func (p *peer) writeFrame(b []byte) error {
	err := writePacket(p.conn, b)
	if err == nil {
		p.txMessages.Add(1)
		p.txBytes.Add(uint64(len(b)))
	}
	return err
}
func (p *peer) receiveCount(b string) { p.rxMessages.Add(1); p.rxBytes.Add(uint64(5 + len(b))) }
func deltaPacket(data []byte) []byte {
	b := make([]byte, 5, len(data)+5)
	binary.BigEndian.PutUint32(b, uint32(len(data)+1))
	b[4] = worldDelta
	return append(b, data...)
}
