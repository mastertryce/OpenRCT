package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"encoding/hex"
	"net"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

func TestEncodeReadFrameMatchesRctclient(t *testing.T) {
	cases := []struct {
		oid  uint32
		want string
	}{
		{0x7924ABD9, "2b01047924abd9b262"},
		{0x959930BF, "2b0104959930bf0d65"},
		{0x5F33284E, "2b01045f33284ed9d3"},
		{0x4E49AEC5, "2b01044e49aec53ad4"},
	}
	for _, tc := range cases {
		got := hex.EncodeToString(EncodeReadFrame(tc.oid))
		if got != tc.want {
			t.Errorf("oid 0x%08X: got %s, want %s", tc.oid, got, tc.want)
		}
	}
}

func TestEscapeRoundtripAndChunking(t *testing.T) {
	payload := []byte{0x3F, 0x00, 0x2B, 0x2D, 0x42}
	wire := EncodeFrame(cmdWrite, 0x2B2D1234, payload)
	var stream []byte
	stream = append(stream, 0x00)
	stream = append(stream, wire...)

	var parser FrameParser
	var frames []Frame
	for i := 0; i < len(stream); i += 3 {
		end := i + 3
		if end > len(stream) {
			end = len(stream)
		}
		frames = append(frames, parser.Feed(stream[i:end])...)
	}
	if len(frames) != 1 {
		t.Fatalf("expected 1 frame, got %d", len(frames))
	}
	if !frames[0].CRCOk {
		t.Fatalf("expected CRCOk=true")
	}
	if frames[0].OID != 0x2B2D1234 {
		t.Fatalf("unexpected OID: 0x%08X", frames[0].OID)
	}
	if !bytes.Equal(frames[0].Payload, payload) {
		t.Fatalf("payload mismatch: got %x want %x", frames[0].Payload, payload)
	}
}

func TestProxyMultiplexingCacheAndReadOnly(t *testing.T) {
	mockLn, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer mockLn.Close()

	var upReads, upWrites atomic.Int32
	var lastWriteOID atomic.Uint32
	socPayload := []byte{0x3F, 0x40, 0x00, 0x00} // 0.75f

	go func() {
		for {
			c, err := mockLn.Accept()
			if err != nil {
				return
			}
			go func(conn net.Conn) {
				defer conn.Close()
				var p FrameParser
				buf := make([]byte, 1024)
				for {
					n, err := conn.Read(buf)
					if err != nil {
						return
					}
					for _, f := range p.Feed(buf[:n]) {
						if !f.CRCOk {
							continue
						}
						switch f.Command {
						case cmdRead:
							upReads.Add(1)
							time.Sleep(25 * time.Millisecond)
							_, _ = conn.Write(EncodeFrame(cmdResponse, f.OID, socPayload))
						case cmdWrite:
							upWrites.Add(1)
							lastWriteOID.Store(f.OID)
							if isReadOnlyAllowedWriteOID(f.OID) {
								_, _ = conn.Write(EncodeFrame(cmdResponse, f.OID, make([]byte, 12)))
							}
						}
					}
				}
			}(c)
		}
	}()

	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()

	// Phase 1: Read-Only without whitelist
	proxy := NewProxy(Config{
		Upstream:        mockLn.Addr().String(),
		Listen:          "127.0.0.1:0",
		LiveCacheTTL:    2 * time.Second,
		SlowCacheTTL:    30 * time.Second,
		ReadOnly:        true,
		UpstreamTimeout: 2 * time.Second,
	})
	go func() { _ = proxy.Start(ctx) }()
	for proxy.Addr() == nil {
		time.Sleep(5 * time.Millisecond)
	}

	const socOID = uint32(0x959930BF)
	const loggerOID = uint32(0x669D02FE)
	const cfgOID = uint32(0xCE266F0F)

	var wg sync.WaitGroup
	readOnce := func() Frame {
		c, err := net.Dial("tcp", proxy.Addr().String())
		if err != nil {
			t.Fatalf("dial proxy: %v", err)
		}
		defer c.Close()
		_, _ = c.Write(EncodeReadFrame(socOID))
		var p FrameParser
		buf := make([]byte, 256)
		_ = c.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			n, err := c.Read(buf)
			if err != nil {
				t.Fatalf("read response: %v", err)
			}
			frames := p.Feed(buf[:n])
			if len(frames) > 0 {
				return frames[0]
			}
		}
	}

	wg.Add(2)
	var f1, f2 Frame
	go func() { defer wg.Done(); f1 = readOnce() }()
	go func() { defer wg.Done(); f2 = readOnce() }()
	wg.Wait()

	if !f1.CRCOk || f1.OID != socOID || !f2.CRCOk || f2.OID != socOID {
		t.Fatalf("invalid responses: f1=%+v f2=%+v", f1, f2)
	}
	if upReads.Load() != 1 {
		t.Fatalf("expected 1 coalesced/cached upstream read, got %d", upReads.Load())
	}

	// Config write must be blocked
	wc, _ := net.Dial("tcp", proxy.Addr().String())
	defer wc.Close()
	_, _ = wc.Write(EncodeFrame(cmdWrite, cfgOID, socPayload))
	time.Sleep(120 * time.Millisecond)
	if proxy.blockedWrites.Load() != 1 || upWrites.Load() != 0 {
		t.Fatalf("expected blocked config write: blocked=%d upWrites=%d", proxy.blockedWrites.Load(), upWrites.Load())
	}

	// logger.* write query MUST pass through
	var ts [4]byte
	binary.BigEndian.PutUint32(ts[:], 1700000000)
	_, _ = wc.Write(EncodeFrame(cmdWrite, loggerOID, ts[:]))
	var lp FrameParser
	buf := make([]byte, 256)
	_ = wc.SetReadDeadline(time.Now().Add(2 * time.Second))
	n, err := wc.Read(buf)
	if err != nil {
		t.Fatalf("expected logger response: %v", err)
	}
	if lf := lp.Feed(buf[:n]); len(lf) != 1 || lf[0].OID != loggerOID {
		t.Fatalf("unexpected logger frame: %+v", lf)
	}
	if upWrites.Load() != 1 || lastWriteOID.Load() != loggerOID {
		t.Fatalf("logger write did not hit upstream cleanly: count=%d last=0x%08X", upWrites.Load(), lastWriteOID.Load())
	}
}
