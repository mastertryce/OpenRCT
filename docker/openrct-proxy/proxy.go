package main

import (
	"context"
	"log"
	"net"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

// Config holds runtime settings for the RCT TCP multiplexing proxy.
type Config struct {
	Upstream        string
	Listen          string
	LiveCacheTTL    time.Duration
	SlowCacheTTL    time.Duration
	ReadOnly        bool
	WriteAllowIPs   []string
	UpstreamTimeout time.Duration
	StatsInterval   time.Duration
	Verbose         bool
}

type cacheEntry struct {
	cmd      byte
	payload  []byte
	storedAt time.Time
}

type proxyReq struct {
	command         byte
	oid             uint32
	wireFrame       []byte
	isWrite         bool
	expectsResponse bool
	replyCh         chan Frame
}

// Proxy multiplexes multiple RCT TCP clients onto a single upstream inverter connection.
type Proxy struct {
	cfg       Config
	allowIPs  map[string]bool
	listener  net.Listener
	highQueue chan proxyReq
	normQueue chan proxyReq

	mu      sync.Mutex
	cache   map[uint32]cacheEntry
	waiters map[uint32][]chan Frame

	totalReqs     atomic.Uint64
	cacheHits     atomic.Uint64
	upstreamReqs  atomic.Uint64
	blockedWrites atomic.Uint64
	activeClients atomic.Int64
	upstreamUp    atomic.Bool
}

// NewProxy constructs a new Proxy instance.
func NewProxy(cfg Config) *Proxy {
	allow := make(map[string]bool, len(cfg.WriteAllowIPs))
	for _, raw := range cfg.WriteAllowIPs {
		ip := strings.TrimSpace(strings.TrimPrefix(raw, "::ffff:"))
		if ip != "" {
			allow[ip] = true
		}
	}
	if cfg.UpstreamTimeout <= 0 {
		cfg.UpstreamTimeout = 2500 * time.Millisecond
	}
	return &Proxy{
		cfg:       cfg,
		allowIPs:  allow,
		highQueue: make(chan proxyReq, 64),
		normQueue: make(chan proxyReq, 256),
		cache:     make(map[uint32]cacheEntry, 128),
		waiters:   make(map[uint32][]chan Frame, 32),
	}
}

func normalizePeerIP(addr net.Addr) string {
	if tcp, ok := addr.(*net.TCPAddr); ok && tcp.IP != nil {
		if v4 := tcp.IP.To4(); v4 != nil {
			return v4.String()
		}
		return tcp.IP.String()
	}
	host, _, err := net.SplitHostPort(addr.String())
	if err != nil {
		return addr.String()
	}
	return strings.TrimPrefix(host, "::ffff:")
}

func (p *Proxy) isWriteAllowed(peerIP string, oid uint32) bool {
	if !p.cfg.ReadOnly {
		return true
	}
	if isReadOnlyAllowedWriteOID(oid) {
		return true
	}
	return p.allowIPs[peerIP]
}

// Addr returns the bound listener address once Run has bound.
func (p *Proxy) Addr() net.Addr {
	p.mu.Lock()
	defer p.mu.Unlock()
	if p.listener == nil {
		return nil
	}
	return p.listener.Addr()
}

// Start binds the TCP listener and begins serving until ctx is cancelled.
func (p *Proxy) Start(ctx context.Context) error {
	ln, err := net.Listen("tcp", p.cfg.Listen)
	if err != nil {
		return err
	}
	p.mu.Lock()
	p.listener = ln
	p.mu.Unlock()

	log.Printf("openrct-proxy listening on %s -> upstream %s (readOnly=%v, liveCache=%s, slowCache=%s, writeAllow=%v)",
		ln.Addr().String(), p.cfg.Upstream, p.cfg.ReadOnly, p.cfg.LiveCacheTTL, p.cfg.SlowCacheTTL, p.cfg.WriteAllowIPs)

	var wg sync.WaitGroup
	wg.Add(1)
	go func() {
		defer wg.Done()
		p.upstreamLoop(ctx)
	}()

	if p.cfg.StatsInterval > 0 {
		wg.Add(1)
		go func() {
			defer wg.Done()
			t := time.NewTicker(p.cfg.StatsInterval)
			defer t.Stop()
			for {
				select {
				case <-ctx.Done():
					return
				case <-t.C:
					tot := p.totalReqs.Load()
					hits := p.cacheHits.Load()
					pct := 0.0
					if tot > 0 {
						pct = float64(hits) / float64(tot) * 100.0
					}
					log.Printf("stats: upstream=%v clients=%d reqs=%d cacheHits=%d (%.0f%%) upstreamReqs=%d blockedWrites=%d",
						p.upstreamUp.Load(), p.activeClients.Load(), tot, hits, pct,
						p.upstreamReqs.Load(), p.blockedWrites.Load())
				}
			}
		}()
	}

	go func() {
		<-ctx.Done()
		_ = ln.Close()
	}()

	for {
		conn, err := ln.Accept()
		if err != nil {
			if ctx.Err() != nil {
				break
			}
			continue
		}
		wg.Add(1)
		go func(c net.Conn) {
			defer wg.Done()
			p.handleClient(ctx, c)
		}(conn)
	}
	wg.Wait()
	return nil
}

func (p *Proxy) handleClient(ctx context.Context, conn net.Conn) {
	defer conn.Close()
	if tc, ok := conn.(*net.TCPConn); ok {
		_ = tc.SetNoDelay(true)
	}
	peerIP := normalizePeerIP(conn.RemoteAddr())
	p.activeClients.Add(1)
	defer p.activeClients.Add(-1)

	if p.cfg.Verbose {
		log.Printf("client connected: %s", conn.RemoteAddr())
		defer log.Printf("client disconnected: %s", conn.RemoteAddr())
	}

	var writeMu sync.Mutex
	sendFrame := func(f Frame) {
		wire := EncodeFrame(f.Command, f.OID, f.Payload)
		writeMu.Lock()
		_ = conn.SetWriteDeadline(time.Now().Add(3 * time.Second))
		_, _ = conn.Write(wire)
		writeMu.Unlock()
	}

	var parser FrameParser
	buf := make([]byte, 4096)

	for {
		if ctx.Err() != nil {
			return
		}
		_ = conn.SetReadDeadline(time.Now().Add(5 * time.Second))
		n, err := conn.Read(buf)
		if err != nil {
			if ne, ok := err.(net.Error); ok && ne.Timeout() {
				continue
			}
			return
		}
		if n == 0 {
			continue
		}
		frames := parser.Feed(buf[:n])
		for _, f := range frames {
			if !f.CRCOk {
				continue
			}
			p.dispatchClientFrame(ctx, peerIP, f, sendFrame)
		}
	}
}

func (p *Proxy) dispatchClientFrame(ctx context.Context, peerIP string, f Frame, sendFrame func(Frame)) {
	p.totalReqs.Add(1)

	switch f.Command {
	case cmdRead:
		ttl := p.cfg.LiveCacheTTL
		if isSlowCacheOID(f.OID) {
			ttl = p.cfg.SlowCacheTTL
		}

		p.mu.Lock()
		if ttl > 0 {
			if ce, ok := p.cache[f.OID]; ok && time.Since(ce.storedAt) <= ttl {
				p.mu.Unlock()
				p.cacheHits.Add(1)
				sendFrame(Frame{Command: ce.cmd, OID: f.OID, Payload: ce.payload, CRCOk: true})
				return
			}
		}

		ch := make(chan Frame, 1)
		if ws, inFlight := p.waiters[f.OID]; inFlight {
			p.waiters[f.OID] = append(ws, ch)
			p.mu.Unlock()
			p.cacheHits.Add(1)
			go func() {
				select {
				case resp, ok := <-ch:
					if ok {
						sendFrame(resp)
					}
				case <-ctx.Done():
				case <-time.After(p.cfg.UpstreamTimeout * 2):
				}
			}()
			return
		}

		p.waiters[f.OID] = []chan Frame{ch}
		p.mu.Unlock()

		req := proxyReq{
			command:         f.Command,
			oid:             f.OID,
			wireFrame:       EncodeReadFrame(f.OID),
			isWrite:         false,
			expectsResponse: true,
		}
		select {
		case p.normQueue <- req:
			go func() {
				select {
				case resp, ok := <-ch:
					if ok {
						sendFrame(resp)
					}
				case <-ctx.Done():
				case <-time.After(p.cfg.UpstreamTimeout * 2):
				}
			}()
		default:
			p.mu.Lock()
			delete(p.waiters, f.OID)
			p.mu.Unlock()
			close(ch)
		}

	case cmdWrite, cmdLongWrite:
		if !p.isWriteAllowed(peerIP, f.OID) {
			p.blockedWrites.Add(1)
			log.Printf("blocked WRITE from %s to OID 0x%08X (read-only)", peerIP, f.OID)
			return
		}
		isLogger := isReadOnlyAllowedWriteOID(f.OID)
		if !isLogger {
			p.mu.Lock()
			delete(p.cache, f.OID)
			p.mu.Unlock()
		}
		var replyCh chan Frame
		if isLogger {
			replyCh = make(chan Frame, 1)
		}
		req := proxyReq{
			command:         f.Command,
			oid:             f.OID,
			wireFrame:       EncodeFrame(f.Command, f.OID, f.Payload),
			isWrite:         true,
			expectsResponse: isLogger,
			replyCh:         replyCh,
		}
		select {
		case p.highQueue <- req:
			if replyCh != nil {
				go func() {
					select {
					case resp, ok := <-replyCh:
						if ok {
							sendFrame(resp)
						}
					case <-ctx.Done():
					case <-time.After(p.cfg.UpstreamTimeout * 2):
					}
				}()
			}
		default:
			log.Printf("high-priority write queue full, dropping OID 0x%08X", f.OID)
		}
	}
}

func (p *Proxy) upstreamLoop(ctx context.Context) {
	var conn net.Conn
	var parser FrameParser
	buf := make([]byte, 4096)

	closeConn := func() {
		if conn != nil {
			_ = conn.Close()
			conn = nil
		}
		p.upstreamUp.Store(false)
		parser.Reset()
	}
	defer closeConn()

	connect := func() bool {
		if conn != nil {
			return true
		}
		d := net.Dialer{Timeout: 3 * time.Second}
		c, err := d.DialContext(ctx, "tcp", p.cfg.Upstream)
		if err != nil {
			if p.cfg.Verbose {
				log.Printf("upstream connect error (%s): %v", p.cfg.Upstream, err)
			}
			return false
		}
		if tc, ok := c.(*net.TCPConn); ok {
			_ = tc.SetNoDelay(true)
		}
		conn = c
		parser.Reset()
		p.upstreamUp.Store(true)
		log.Printf("connected to upstream inverter %s", p.cfg.Upstream)
		return true
	}

	failWaiters := func(oid uint32) {
		p.mu.Lock()
		ws := p.waiters[oid]
		delete(p.waiters, oid)
		p.mu.Unlock()
		for _, ch := range ws {
			close(ch)
		}
	}

	for {
		var req proxyReq
		// Priority: always drain highQueue before normQueue.
		select {
		case <-ctx.Done():
			return
		case req = <-p.highQueue:
		default:
			select {
			case <-ctx.Done():
				return
			case req = <-p.highQueue:
			case req = <-p.normQueue:
			}
		}

		if !connect() {
			if !req.isWrite {
				failWaiters(req.oid)
			} else if req.replyCh != nil {
				close(req.replyCh)
			}
			select {
			case <-ctx.Done():
				return
			case <-time.After(1500 * time.Millisecond):
			}
			continue
		}

		p.upstreamReqs.Add(1)
		_ = conn.SetWriteDeadline(time.Now().Add(2 * time.Second))
		if _, err := conn.Write(req.wireFrame); err != nil {
			closeConn()
			// Retry once immediately on a fresh TCP connection (handles stale keep-alive sockets).
			retryOk := false
			if connect() {
				_ = conn.SetWriteDeadline(time.Now().Add(2 * time.Second))
				if _, err2 := conn.Write(req.wireFrame); err2 == nil {
					retryOk = true
				} else {
					closeConn()
				}
			}
			if !retryOk {
				if !req.isWrite {
					failWaiters(req.oid)
				} else if req.replyCh != nil {
					close(req.replyCh)
				}
				continue
			}
		}

		if !req.expectsResponse {
			// Give inverter brief pacing window after config WRITE.
			select {
			case <-ctx.Done():
				return
			case <-time.After(80 * time.Millisecond):
			}
			continue
		}

		deadline := time.Now().Add(p.cfg.UpstreamTimeout)
		var matched *Frame
		for time.Now().Before(deadline) {
			_ = conn.SetReadDeadline(deadline)
			n, err := conn.Read(buf)
			if err != nil {
				if ne, ok := err.(net.Error); ok && ne.Timeout() {
					break
				}
				closeConn()
				break
			}
			for _, rf := range parser.Feed(buf[:n]) {
				if rf.CRCOk && rf.OID == req.oid {
					cp := rf
					matched = &cp
					break
				}
			}
			if matched != nil {
				break
			}
		}

		if req.isWrite {
			if matched != nil && req.replyCh != nil {
				req.replyCh <- *matched
			}
			if req.replyCh != nil {
				close(req.replyCh)
			}
			continue
		}

		p.mu.Lock()
		ws := p.waiters[req.oid]
		delete(p.waiters, req.oid)
		if matched != nil {
			p.cache[req.oid] = cacheEntry{
				cmd:      matched.Command,
				payload:  matched.Payload,
				storedAt: time.Now(),
			}
		}
		p.mu.Unlock()

		for _, ch := range ws {
			if matched != nil {
				ch <- *matched
			}
			close(ch)
		}
	}
}
