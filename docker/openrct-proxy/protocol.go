package main

import (
	"encoding/binary"
)

const (
	startToken  byte = 0x2B // '+'
	escapeToken byte = 0x2D // '-'

	cmdRead         byte = 0x01
	cmdWrite        byte = 0x02
	cmdLongWrite    byte = 0x03
	cmdResponse     byte = 0x05
	cmdLongResponse byte = 0x06
)

// Frame represents a decoded RCT Power serial/TCP frame.
type Frame struct {
	Command byte
	OID     uint32
	Payload []byte
	CRCOk   bool
}

// CRC16CCITT computes RCT Power's CRC16-CCITT (poly 0x1021, init 0xFFFF)
// with an implicit trailing 0x00 pad byte when the unescaped length is odd.
func CRC16CCITT(data []byte) uint16 {
	var crc uint16 = 0xFFFF
	n := len(data)
	pad := (n & 1) != 0
	for i := 0; i < n; i++ {
		crc ^= uint16(data[i]) << 8
		for bit := 0; bit < 8; bit++ {
			if crc&0x8000 != 0 {
				crc = (crc << 1) ^ 0x1021
			} else {
				crc <<= 1
			}
		}
	}
	if pad {
		// Implicit 0x00 byte XOR does not change high byte; just shift 8 rounds.
		for bit := 0; bit < 8; bit++ {
			if crc&0x8000 != 0 {
				crc = (crc << 1) ^ 0x1021
			} else {
				crc <<= 1
			}
		}
	}
	return crc
}

func escapeAndWrap(rawWithCRC []byte) []byte {
	out := make([]byte, 0, len(rawWithCRC)+8)
	out = append(out, startToken)
	for _, b := range rawWithCRC {
		if b == startToken || b == escapeToken {
			out = append(out, escapeToken)
		}
		out = append(out, b)
	}
	return out
}

// EncodeReadFrame builds a CRC-protected, escaped READ frame for an OID.
func EncodeReadFrame(oid uint32) []byte {
	var raw [8]byte
	raw[0] = cmdRead
	raw[1] = 0x04
	binary.BigEndian.PutUint32(raw[2:6], oid)
	crc := CRC16CCITT(raw[:6])
	binary.BigEndian.PutUint16(raw[6:8], crc)
	return escapeAndWrap(raw[:])
}

// EncodeFrame builds a CRC-protected, escaped WRITE / LONG_WRITE / RESPONSE / LONG_RESPONSE frame.
func EncodeFrame(cmd byte, oid uint32, payload []byte) []byte {
	totalLen := 4 + len(payload)
	useLong := cmd == cmdLongWrite || cmd == cmdLongResponse || totalLen > 255
	if useLong {
		if cmd == cmdWrite {
			cmd = cmdLongWrite
		} else if cmd == cmdResponse {
			cmd = cmdLongResponse
		}
	}

	hdrLen := 2
	if useLong {
		hdrLen = 3
	}
	raw := make([]byte, hdrLen+4+len(payload)+2)
	raw[0] = cmd
	if useLong {
		binary.BigEndian.PutUint16(raw[1:3], uint16(totalLen))
		binary.BigEndian.PutUint32(raw[3:7], oid)
		copy(raw[7:], payload)
	} else {
		raw[1] = byte(totalLen)
		binary.BigEndian.PutUint32(raw[2:6], oid)
		copy(raw[6:], payload)
	}
	crcPos := len(raw) - 2
	crc := CRC16CCITT(raw[:crcPos])
	binary.BigEndian.PutUint16(raw[crcPos:], crc)
	return escapeAndWrap(raw)
}

type parserState int

const (
	stateWaitStart parserState = iota
	stateReadCommand
	stateReadLengthHi
	stateReadLengthLo
	stateReadBody
	stateReadCrcHi
	stateReadCrcLo
)

// FrameParser incrementally decodes RCT frames from an arbitrary TCP byte stream.
type FrameParser struct {
	state       parserState
	escaping    bool
	isLong      bool
	command     byte
	length      uint16
	body        []byte
	crcInput    []byte
	receivedCRC uint16
}

// Reset discards any partial frame state.
func (p *FrameParser) Reset() {
	p.state = stateWaitStart
	p.escaping = false
	p.isLong = false
	p.command = 0
	p.length = 0
	p.body = p.body[:0]
	p.crcInput = p.crcInput[:0]
	p.receivedCRC = 0
}

// Feed consumes raw stream bytes and returns all completed frames.
func (p *FrameParser) Feed(chunk []byte) []Frame {
	var out []Frame
	for _, b := range chunk {
		if p.state == stateWaitStart {
			if p.escaping {
				p.escaping = false
				continue
			}
			if b == escapeToken {
				p.escaping = true
				continue
			}
			if b == startToken {
				p.state = stateReadCommand
				p.body = p.body[:0]
				p.crcInput = p.crcInput[:0]
				p.length = 0
				p.isLong = false
			}
			continue
		}

		if !p.escaping && b == escapeToken {
			p.escaping = true
			continue
		}
		if !p.escaping && b == startToken {
			p.state = stateReadCommand
			p.body = p.body[:0]
			p.crcInput = p.crcInput[:0]
			p.length = 0
			p.isLong = false
			continue
		}
		p.escaping = false

		switch p.state {
		case stateReadCommand:
			p.command = b
			p.crcInput = append(p.crcInput, b)
			p.isLong = (b == cmdLongWrite || b == cmdLongResponse)
			if p.isLong {
				p.state = stateReadLengthHi
			} else {
				p.state = stateReadLengthLo
			}
		case stateReadLengthHi:
			p.length = uint16(b) << 8
			p.crcInput = append(p.crcInput, b)
			p.state = stateReadLengthLo
		case stateReadLengthLo:
			p.length |= uint16(b)
			p.crcInput = append(p.crcInput, b)
			if p.length < 4 || p.length > 8192 {
				p.Reset()
			} else {
				p.state = stateReadBody
			}
		case stateReadBody:
			p.body = append(p.body, b)
			p.crcInput = append(p.crcInput, b)
			if len(p.body) >= int(p.length) {
				p.state = stateReadCrcHi
			}
		case stateReadCrcHi:
			p.receivedCRC = uint16(b) << 8
			p.state = stateReadCrcLo
		case stateReadCrcLo:
			p.receivedCRC |= uint16(b)
			if len(p.body) >= 4 {
				oid := binary.BigEndian.Uint32(p.body[:4])
				payload := make([]byte, len(p.body)-4)
				copy(payload, p.body[4:])
				crcOk := CRC16CCITT(p.crcInput) == p.receivedCRC
				out = append(out, Frame{
					Command: p.command,
					OID:     oid,
					Payload: payload,
					CRCOk:   crcOk,
				})
			}
			p.Reset()
		}
	}
	return out
}

// readOnlyAllowedWriteOIDs lists all 45 RCT logger.* timeseries & event-log query OIDs
// that require a WRITE frame containing the end timestamp to retrieve historical data.
var readOnlyAllowedWriteOIDs = map[uint32]bool{
	0xFCF4E78D: true, // logger.day_ea_log_ts
	0xE04C3900: true, // logger.day_eac_log_ts
	0x0DF164DE: true, // logger.day_eb_log_ts
	0x60A9A532: true, // logger.day_eext_log_ts
	0xB20D1AD6: true, // logger.day_egrid_feed_log_ts
	0x05C7CFB1: true, // logger.day_egrid_load_log_ts
	0xCA6D6472: true, // logger.day_eload_log_ts
	0x6F3876BC: true, // logger.error_log_time_stamp
	0x50B441C1: true, // logger.minutes_ea_log_ts
	0x21879805: true, // logger.minutes_eac1_log_ts
	0x554D8FEE: true, // logger.minutes_eac2_log_ts
	0xE29C24EB: true, // logger.minutes_eac3_log_ts
	0x669D02FE: true, // logger.minutes_eac_log_ts
	0x1D49380A: true, // logger.minutes_eb_log_ts
	0xCBDAD315: true, // logger.minutes_ebat_log_ts
	0x3906A1D0: true, // logger.minutes_eext_log_ts
	0xA60082A9: true, // logger.minutes_egrid_feed_log_ts
	0x9247DB99: true, // logger.minutes_egrid_load_log_ts
	0xA7C708EB: true, // logger.minutes_eload_log_ts
	0x5293B668: true, // logger.minutes_soc_log_ts
	0x76C9A0BD: true, // logger.minutes_soc_targ_log_ts
	0x132AA71E: true, // logger.minutes_temp2_log_ts
	0xD3E94E6B: true, // logger.minutes_temp_bat_log_ts
	0xF76DE445: true, // logger.minutes_temp_log_ts
	0x72ACC0BF: true, // logger.minutes_ua_log_ts
	0x0FA29566: true, // logger.minutes_ub_log_ts
	0x064E4340: true, // logger.minutes_ubat_log_ts
	0x5411CE1B: true, // logger.minutes_ul1_log_ts
	0x488052BA: true, // logger.minutes_ul2_log_ts
	0x095AFAA8: true, // logger.minutes_ul3_log_ts
	0x2F0A6B15: true, // logger.month_ea_log_ts
	0xF28341E2: true, // logger.month_eac_log_ts
	0x6B5A56C2: true, // logger.month_eb_log_ts
	0xE4DC040A: true, // logger.month_eext_log_ts
	0x921997EE: true, // logger.month_egrid_feed_log_ts
	0x5D34D09D: true, // logger.month_egrid_load_log_ts
	0x431509D1: true, // logger.month_eload_log_ts
	0x4C14CC7C: true, // logger.year_ea_log_ts
	0x70BD7C46: true, // logger.year_eac_log_ts
	0x34ECA9CA: true, // logger.year_eb_log_ts
	0x4E9D95A6: true, // logger.year_eext_log_ts
	0x19B814F2: true, // logger.year_egrid_feed_log_ts
	0xC55EF32E: true, // logger.year_egrid_load_log_ts
	0xE5FBCC6F: true, // logger.year_eload_log_ts
	0x2A449E89: true, // logger.year_log_ts
}

// slowCacheOIDs lists relatively static metadata & long-term energy counters.
var slowCacheOIDs = map[uint32]bool{
	0xEBC62737: true, 0x7924ABD9: true, 0xDDD1C2D0: true, 0xBF9B6042: true, // device name, SN, SW
	0x16A1F844: true, 0x9D785E8C: true,                                     // BMS SN & SW
	0xFBF6D834: true, 0x99396810: true, 0x73489528: true, 0x257B7612: true, 0x4E699086: true, 0x162491E8: true,
	0xA6C4FD4A: true, 0x0CFA8BC4: true, 0x5BA122A5: true, 0x89B25F4B: true, 0x5A9EEFF0: true, 0x2A30A97E: true,
	0x6388556C: true, 0xA54C4685: true, 0xC8BA1729: true, 0x086C75B0: true, 0xA40906BF: true, 0xEEA3F59B: true,
	0x81AE960B: true, 0x7AB9B045: true, 0xAF64D0FE: true, 0xBD55D796: true, 0xFC724A9E: true, 0x68EEFD3D: true,
	0x10970E9D: true, 0xC0CC81B6: true, 0xB1EF67CE: true,
	0xF0BE6429: true, 0xC7D3B479: true, 0xEFF4B537: true,
	0x126ABC86: true, 0xDE17F021: true, 0x62FBE7DC: true,
	0x65B624AB: true, 0x26EFFC2F: true, 0x44D4C533: true,
	0x46892579: true, 0x96E32D11: true,
	0x011F41DB: true, 0xE24B00BD: true, 0x15AB1A61: true, 0x6599E3D3: true, 0x592B13DF: true,
	0x9A33F9B7: true, 0x40B07CA4: true, 0xF52C0B50: true, 0x47A1DACA: true, 0x7AF0AD03: true,
}

func isReadOnlyAllowedWriteOID(oid uint32) bool {
	return readOnlyAllowedWriteOIDs[oid]
}

func isSlowCacheOID(oid uint32) bool {
	return slowCacheOIDs[oid]
}
