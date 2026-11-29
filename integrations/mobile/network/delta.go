package main

import (
	"bytes"
	"encoding/binary"
	"hash/crc32"
)

// Each record is a uint16 size. Its high bit marks a copy from a uint32 offset
// in the previous complete snapshot; otherwise the record holds literal bytes.
func encodeWorldDelta(base, next []byte) []byte {
	if len(base) < 128 || len(next) < 128 {
		return nil
	}
	const block = 32
	index := make(map[uint64]int, len(base)/block)
	for i := 0; i+block <= len(base); i += block {
		index[binary.LittleEndian.Uint64(base[i:])] = i
	}
	out := binary.BigEndian.AppendUint32(nil, crc32.ChecksumIEEE(base))
	out = binary.BigEndian.AppendUint32(out, uint32(len(next)))
	out = binary.BigEndian.AppendUint32(out, crc32.ChecksumIEEE(next))
	literal := func(data []byte) {
		for len(data) > 0 {
			n := min(len(data), 0x7fff)
			out = binary.BigEndian.AppendUint16(out, uint16(n))
			out = append(out, data[:n]...)
			data = data[n:]
		}
	}
	start := 0
	for i := 0; i+block <= len(next); {
		at, exists := index[binary.LittleEndian.Uint64(next[i:])]
		if !exists || !bytes.Equal(next[i:i+block], base[at:at+block]) {
			i++
			continue
		}
		n := block
		limit := min(len(next)-i, len(base)-at, 0x7fff)
		for n < limit && next[i+n] == base[at+n] {
			n++
		}
		literal(next[start:i])
		out = binary.BigEndian.AppendUint16(out, 0x8000|uint16(n))
		out = binary.BigEndian.AppendUint32(out, uint32(at))
		i += n
		start = i
	}
	literal(next[start:])
	if len(out) >= len(next) {
		return nil
	}
	return out
}
func decodeWorldDelta(base, delta []byte) ([]byte, error) {
	if len(delta) < 12 || crc32.ChecksumIEEE(base) != binary.BigEndian.Uint32(delta) {
		return nil, badPacket
	}
	size := binary.BigEndian.Uint32(delta[4:])
	checksum := binary.BigEndian.Uint32(delta[8:])
	if size > maxWorld {
		return nil, badPacket
	}
	out := make([]byte, 0, int(size))
	delta = delta[12:]
	for len(delta) > 0 {
		if len(delta) < 2 {
			return nil, badPacket
		}
		code := binary.BigEndian.Uint16(delta)
		delta = delta[2:]
		n := int(code & 0x7fff)
		if n == 0 || n > int(size)-len(out) {
			return nil, badPacket
		}
		if code&0x8000 != 0 {
			if len(delta) < 4 {
				return nil, badPacket
			}
			at := binary.BigEndian.Uint32(delta)
			delta = delta[4:]
			if uint64(at)+uint64(n) > uint64(len(base)) {
				return nil, badPacket
			}
			out = append(out, base[int(at):int(at)+n]...)
		} else {
			if len(delta) < n {
				return nil, badPacket
			}
			out = append(out, delta[:n]...)
			delta = delta[n:]
		}
	}
	if len(out) != int(size) || crc32.ChecksumIEEE(out) != checksum {
		return nil, badPacket
	}
	return out, nil
}
