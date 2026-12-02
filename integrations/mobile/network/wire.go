package main

import (
	"crypto"
	"crypto/hmac"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"encoding/base64"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"io"
	"math/big"
	"net"
	"strings"
	"sync"
	"sync/atomic"
	"time"
	"unicode"
	"unicode/utf16"
	"unicode/utf8"
)

const (
	challenge byte = 1 + iota
	login
	welcome
	member
	start
	input
	world
	reject
	heartbeat
	capabilityAck
	worldDelta
	ping
	pong
	roomDetails
	udpOffer
)
const maxInput = 16 * 1024
const maxWorld = 1024 * 1024

var badPacket = errors.New("Invalid LAN message")

func validName(s string, max int) bool {
	return s != "" && strings.TrimSpace(s) == s && utf8.ValidString(s) && len(utf16.Encode([]rune(s))) <= max && strings.IndexFunc(s, unicode.IsControl) < 0
}
func randomID() (string, error) {
	var b [16]byte
	_, err := rand.Read(b[:])
	return hex.EncodeToString(b[:]), err
}
func identityID(key *rsa.PublicKey) string {
	v := sha256.Sum256(key.N.Bytes())
	return hex.EncodeToString(v[:16])
}
func validID(s string) bool {
	if s == "host" {
		return true
	}
	if len(s) != 32 {
		return false
	}
	_, e := hex.DecodeString(s)
	return e == nil
}
func proof(secret, material string) []byte {
	h := hmac.New(sha256.New, []byte(secret))
	h.Write([]byte(material))
	return h.Sum(nil)
}
func makeLogin(secret, nonce, name string, key *rsa.PrivateKey) (string, error) {
	parts := strings.Split(nonce, ":")
	if len(parts) != 3 || parts[0] != "CASECOOP/1" || len(parts[1]) != 32 || len(parts[2]) != 32 || !validID(parts[1]) || !validID(parts[2]) {
		return "", badPacket
	}
	modulus := base64.StdEncoding.EncodeToString(key.N.Bytes())
	material := strings.Join([]string{nonce, name, modulus, "AQAB"}, "\x00")
	digest := sha256.Sum256([]byte(material))
	sig, e := rsa.SignPKCS1v15(rand.Reader, key, crypto.SHA256, digest[:])
	if e != nil {
		return "", e
	}
	return strings.Join([]string{name, modulus, "AQAB", base64.StdEncoding.EncodeToString(proof(secret, material)), base64.StdEncoding.EncodeToString(sig)}, "\x00"), nil
}
func verifyLogin(secret, nonce, body string) (string, string, error) {
	if len(body) > 1024 {
		return "", "", badPacket
	}
	f := strings.Split(body, "\x00")
	if len(f) != 5 || !validName(f[0], 32) || len(f[1]) != 344 || f[2] != "AQAB" || len(f[3]) != 44 || len(f[4]) != 344 {
		return "", "", badPacket
	}
	mod, e := base64.StdEncoding.DecodeString(f[1])
	if e != nil || len(mod) != 256 {
		return "", "", badPacket
	}
	material := strings.Join([]string{nonce, f[0], f[1], f[2]}, "\x00")
	mac, e := base64.StdEncoding.DecodeString(f[3])
	if e != nil || !hmac.Equal(mac, proof(secret, material)) {
		return "", "", errors.New("Неверный пароль")
	}
	key := &rsa.PublicKey{N: new(big.Int).SetBytes(mod), E: 65537}
	sig, e := base64.StdEncoding.DecodeString(f[4])
	digest := sha256.Sum256([]byte(material))
	if e != nil || rsa.VerifyPKCS1v15(key, crypto.SHA256, digest[:], sig) != nil {
		return "", "", badPacket
	}
	return identityID(key), f[0], nil
}

func packet(kind byte, body string) []byte {
	b := make([]byte, 5+len(body))
	binary.BigEndian.PutUint32(b, uint32(len(body)+1))
	b[4] = kind
	copy(b[5:], body)
	return b
}
func readPacket(conn net.Conn, limit int) (byte, string, error) {
	var header [5]byte
	if _, e := io.ReadFull(conn, header[:]); e != nil {
		return 0, "", e
	}
	n := binary.BigEndian.Uint32(header[:4])
	if n < 1 || n > uint32(limit+1) || (header[4] != world && header[4] != worldDelta && n > maxInput+1) {
		return 0, "", badPacket
	}
	body := make([]byte, n-1)
	if _, e := io.ReadFull(conn, body); e != nil {
		return 0, "", e
	}
	if header[4] != worldDelta && !utf8.Valid(body) {
		return 0, "", badPacket
	}
	return header[4], string(body), nil
}
func writePacket(conn net.Conn, buf []byte) error {
	conn.SetWriteDeadline(time.Now().Add(10 * time.Second))
	for len(buf) > 0 {
		n, e := conn.Write(buf)
		if e != nil {
			return e
		}
		if n <= 0 {
			return io.ErrShortWrite
		}
		buf = buf[n:]
	}
	return nil
}

type peer struct {
	conn                                                        net.Conn
	id                                                          string
	mu                                                          sync.Mutex
	pending                                                     [][]byte
	latest                                                      []byte
	size                                                        int
	signal                                                      chan struct{}
	done                                                        chan struct{}
	once                                                        sync.Once
	extended                                                    atomic.Bool
	rxBytes, txBytes, rxMessages, txMessages, coalesced, deltas atomic.Uint64
	// Accessed under the owning session lock.
	udp                            *udpMonitor
	udpRequested, udpAttempted     bool
	lastProbe, lastPanel           time.Time
	pingToken, lastSample, samples uint64
	rtt, jitter                    float64
}

func newPeer(c net.Conn) *peer {
	return &peer{conn: c, signal: make(chan struct{}, 1), done: make(chan struct{})}
}
func (p *peer) close() { p.once.Do(func() { close(p.done); p.conn.Close() }) }
func (p *peer) queue(b []byte) {
	p.mu.Lock()
	if b[4] == world {
		if p.latest != nil {
			p.coalesced.Add(1)
		}
		p.latest = b
	} else {
		if p.size+len(b) > 4*maxWorld {
			p.mu.Unlock()
			p.close()
			return
		}
		p.pending = append(p.pending, b)
		p.size += len(b)
	}
	p.mu.Unlock()
	select {
	case p.signal <- struct{}{}:
	default:
	}
}
func (p *peer) take() []byte {
	p.mu.Lock()
	defer p.mu.Unlock()
	if len(p.pending) > 0 {
		b := p.pending[0]
		p.pending[0] = nil
		p.pending = p.pending[1:]
		p.size -= len(b)
		return b
	}
	b := p.latest
	p.latest = nil
	return b
}
func requiresFullWorld(last, now time.Time) bool {
	return last.IsZero() || now.Sub(last) >= 5*time.Second
}

func (p *peer) writeLoop() {
	var baseline []byte
	var lastFull time.Time
	ticker := time.NewTicker(3 * time.Second)
	defer ticker.Stop()
	defer p.close()
	for {
		select {
		case <-p.done:
			return
		case <-ticker.C:
			if p.writeFrame(packet(heartbeat, "")) != nil {
				return
			}
		case <-p.signal:
		}
		for {
			b := p.take()
			if b == nil {
				break
			}
			if b[4] == world && p.extended.Load() {
				current := b[5:]
				now := time.Now()
				var delta []byte
				if !requiresFullWorld(lastFull, now) {
					delta = encodeWorldDelta(baseline, current)
				}
				if delta != nil {
					b = deltaPacket(delta)
					p.deltas.Add(1)
				} else {
					lastFull = now
				}
				baseline = current
			}
			if p.writeFrame(b) != nil || b[4] == reject {
				return
			}
		}
	}
}
