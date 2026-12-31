package main

import (
	"context"
	"flag"
	"log"
	"os"
	"os/signal"
	"strconv"
	"strings"
	"syscall"
	"time"
)

func envStr(key, def string) string {
	if v := strings.TrimSpace(os.Getenv(key)); v != "" {
		return v
	}
	return def
}

func envInt(key string, def int) int {
	v := strings.TrimSpace(os.Getenv(key))
	if v == "" {
		return def
	}
	n, err := strconv.Atoi(v)
	if err != nil {
		return def
	}
	return n
}

func envBool(key string, def bool) bool {
	v := strings.ToLower(strings.TrimSpace(os.Getenv(key)))
	switch v {
	case "1", "true", "yes", "on":
		return true
	case "0", "false", "no", "off":
		return false
	default:
		return def
	}
}

func main() {
	upstream := flag.String("upstream", envStr("RCT_UPSTREAM", "192.168.178.100:8899"), "Inverter TCP address (host:port)")
	listen := flag.String("listen", envStr("RCT_LISTEN", "0.0.0.0:8899"), "Proxy listen address (host:port)")
	cacheMs := flag.Int("cache-ms", envInt("RCT_CACHE_MS", 2500), "Live telemetry cache TTL in ms")
	slowCacheMs := flag.Int("slow-cache-ms", envInt("RCT_SLOW_CACHE_MS", 30000), "Slow/static OID cache TTL in ms")
	readOnly := flag.Bool("read-only", envBool("RCT_READ_ONLY", true), "Block config WRITEs except logger.* queries and whitelisted IPs")
	allowIPs := flag.String("write-allow-ips", envStr("RCT_WRITE_ALLOW_IPS", ""), "Comma-separated IPs allowed to WRITE when read-only is enabled")
	timeoutMs := flag.Int("upstream-timeout-ms", envInt("RCT_UPSTREAM_TIMEOUT_MS", 2500), "Upstream response timeout in ms")
	statsSec := flag.Int("stats-sec", envInt("RCT_STATS_SEC", 60), "Periodic stats log interval in seconds (0 to disable)")
	verbose := flag.Bool("verbose", envBool("RCT_VERBOSE", false), "Enable verbose client connect/disconnect logs")
	flag.Parse()

	var allowList []string
	for _, part := range strings.Split(*allowIPs, ",") {
		if t := strings.TrimSpace(part); t != "" {
			allowList = append(allowList, t)
		}
	}

	cfg := Config{
		Upstream:        *upstream,
		Listen:          *listen,
		LiveCacheTTL:    time.Duration(*cacheMs) * time.Millisecond,
		SlowCacheTTL:    time.Duration(*slowCacheMs) * time.Millisecond,
		ReadOnly:        *readOnly,
		WriteAllowIPs:   allowList,
		UpstreamTimeout: time.Duration(*timeoutMs) * time.Millisecond,
		StatsInterval:   time.Duration(*statsSec) * time.Second,
		Verbose:         *verbose,
	}

	ctx, stop := signal.NotifyContext(context.Background(), syscall.SIGINT, syscall.SIGTERM)
	defer stop()

	proxy := NewProxy(cfg)
	if err := proxy.Start(ctx); err != nil {
		log.Fatalf("openrct-proxy fatal: %v", err)
	}
	log.Println("openrct-proxy stopped cleanly")
}
