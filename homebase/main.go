// homebase is the backend service for Öffi Display:
//   - Stolen-mode Wi-Fi scan beacons (/v1/beacon, /v1/beacons, /v1/devices)
//   - Hourly battery liveness heartbeats (/v1/heartbeat) stored in SQLite
//     with ntfy.sh overdue alerting
//   - Remote device configuration with TOFU per-device secrets (/v1/config)
//   - Password-protected /admin web UI (heartbeat status + remote config)
//
// Env:
//   LISTEN_ADDR          listen address                  (default ":8080")
//   DATA_DIR             where data files go             (default "/data")
//   DB_PATH              SQLite database path            (default "<DATA_DIR>/heartbeat.db")
//   HOMEBASE_TOKEN       shared bearer token; if set, device requests without
//                        "Authorization: Bearer <token>" are rejected
//   ADMIN_PASSWORD_HASH  bcrypt hash (raw or base64) for /admin login;
//                        if unset, /admin and /admin/api/* fail closed (503)
//   SESSION_SECRET       HMAC key for /admin session cookies (random if unset)
//   NTFY_URL             full ntfy topic URL for overdue heartbeat alerts
//   NTFY_USER            optional ntfy Basic auth username (with NTFY_PASS)
//   NTFY_PASS            optional ntfy Basic auth password (with NTFY_USER)
//   NTFY_TOKEN           optional ntfy Bearer token (overrides Basic auth)
//   HEARTBEAT_INTERVAL   expected heartbeat interval     (default "60m")
//   HEARTBEAT_GRACE      overdue grace period            (default "10m")
//   THEFT_ALERT_COOLDOWN min interval between repeat theft alerts per device
//                        from the same IP                (default "10m")
package main

import (
	"context"
	"crypto/subtle"
	"encoding/base64"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"time"

	"golang.org/x/crypto/bcrypt"
)

const maxBodyBytes = 64 * 1024

var deviceRe = regexp.MustCompile(`^[0-9a-fA-F:-]{1,32}$`)

type theftAlertKey struct {
	device     string
	remoteAddr string
}

type server struct {
	dataDir            string
	homebaseToken      string
	adminPassHash      []byte
	sessionSecret      []byte
	store              *HeartbeatStore
	ntfyCfg            NtfyConfig
	theftAlertCooldown time.Duration
	theftAlertMu       sync.Mutex
	lastTheftAlert     map[theftAlertKey]time.Time
	filesMu            sync.Mutex // serializes beacon JSONL appends
	configsMu          sync.Mutex // serializes remote config JSON reads/writes
	loginSem           chan struct{}
	now                func() time.Time
}

func envOr(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
}

func parseDurationEnv(key string, fallback time.Duration) time.Duration {
	v := strings.TrimSpace(os.Getenv(key))
	if v == "" {
		return fallback
	}
	d, err := time.ParseDuration(v)
	if err != nil || d <= 0 {
		log.Printf("invalid %s=%q, using default %s", key, v, fallback)
		return fallback
	}
	return d
}

func clientIP(r *http.Request) string {
	if fwd := r.Header.Get("X-Forwarded-For"); fwd != "" {
		return strings.TrimSpace(strings.SplitN(fwd, ",", 2)[0])
	}
	host, _, err := net.SplitHostPort(r.RemoteAddr)
	if err != nil {
		return r.RemoteAddr
	}
	return host
}

func (s *server) authorized(r *http.Request) bool {
	if s.homebaseToken == "" {
		return true
	}
	want := "Bearer " + s.homebaseToken
	got := r.Header.Get("Authorization")
	return subtle.ConstantTimeCompare([]byte(got), []byte(want)) == 1
}

func (s *server) handleBeacon(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if !s.authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}

	// Keep the body as a raw map so future firmware fields survive the
	// round-trip into storage untouched.
	var rep map[string]any
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, maxBodyBytes))
	if err := dec.Decode(&rep); err != nil {
		http.Error(w, "bad beacon", http.StatusBadRequest)
		return
	}
	device, _ := rep["device"].(string)
	if !deviceRe.MatchString(device) {
		http.Error(w, "bad beacon", http.StatusBadRequest)
		return
	}
	wifiCount, _ := rep["wifis"].([]any)
	reportBytes, err := json.Marshal(rep)
	if err != nil {
		http.Error(w, "encode error", http.StatusInternalServerError)
		return
	}

	ip := clientIP(r)
	ts := s.now().UTC()
	if _, err := s.store.RecordBeacon(ts, device, ip, len(wifiCount), string(reportBytes)); err != nil {
		log.Printf("beacon store error for %s: %v", device, err)
		http.Error(w, "store error", http.StatusInternalServerError)
		return
	}

	log.Printf("beacon from %s via %s: %d wifis", device, ip, len(wifiCount))
	s.maybeNotifyTheftBeacon(ts, device, ip, len(wifiCount))
	// 204 is load-bearing: the device treats exactly 204 as "delivered";
	// captive portals answering 200 must not count.
	w.WriteHeader(http.StatusNoContent)
}

func (s *server) maybeNotifyTheftBeacon(ts time.Time, device, ip string, wifiCount int) {
	if s.ntfyCfg.URL == "" {
		return
	}
	cooldown := s.theftAlertCooldown
	if cooldown <= 0 {
		cooldown = 10 * time.Minute
	}

	key := theftAlertKey{device: device, remoteAddr: ip}

	s.theftAlertMu.Lock()
	if s.lastTheftAlert == nil {
		s.lastTheftAlert = make(map[theftAlertKey]time.Time)
	}
	for k, sentAt := range s.lastTheftAlert {
		if ts.Sub(sentAt) >= cooldown {
			delete(s.lastTheftAlert, k)
		}
	}
	prev, hadPrev := s.lastTheftAlert[key]
	if hadPrev && ts.Sub(prev) < cooldown {
		s.theftAlertMu.Unlock()
		return
	}
	s.lastTheftAlert[key] = ts
	s.theftAlertMu.Unlock()

	cfg := s.ntfyCfg
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
		defer cancel()
		if err := sendTheftBeaconNotification(ctx, cfg, device, ip, wifiCount, ts); err != nil {
			log.Printf("theft beacon ntfy error for %s: %v", device, err)
			s.theftAlertMu.Lock()
			if s.lastTheftAlert[key].Equal(ts) {
				if hadPrev {
					s.lastTheftAlert[key] = prev
				} else {
					delete(s.lastTheftAlert, key)
				}
			}
			s.theftAlertMu.Unlock()
			return
		}
		log.Printf("sent theft beacon ntfy alert for %s via %s to %s", device, ip, cfg.URL)
	}()
}

// handleHeartbeat records a lightweight liveness ping from the battery variant.
// Accepts an empty body or an optional JSON object with {"device": "..."}.
func (s *server) handleHeartbeat(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if !s.authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}

	var device string
	if r.Body != nil {
		var body struct {
			Device string `json:"device"`
		}
		dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4096))
		if err := dec.Decode(&body); err != nil && !errors.Is(err, io.EOF) {
			http.Error(w, "bad heartbeat", http.StatusBadRequest)
			return
		}
		if body.Device != "" && deviceRe.MatchString(body.Device) {
			device = body.Device
		}
	}

	ip := clientIP(r)
	ts := s.now().UTC()
	if _, err := s.store.Record(ts, device, ip); err != nil {
		log.Printf("heartbeat store error: %v", err)
		http.Error(w, "store error", http.StatusInternalServerError)
		return
	}
	log.Printf("heartbeat from %q via %s", device, ip)
	w.WriteHeader(http.StatusNoContent)
}

// handleBeacons dumps the stored theft-beacon timeline as NDJSON for ?device=<mac> (auth required).
func (s *server) handleBeacons(w http.ResponseWriter, r *http.Request) {
	if !s.authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	device := r.URL.Query().Get("device")
	if !deviceRe.MatchString(device) {
		http.Error(w, "missing/bad device param", http.StatusBadRequest)
		return
	}
	beacons, err := s.store.BeaconsForDevice(device)
	if err != nil {
		log.Printf("beacons query %s: %v", device, err)
		http.Error(w, "store error", http.StatusInternalServerError)
		return
	}
	if len(beacons) == 0 {
		http.Error(w, "no beacons for device", http.StatusNotFound)
		return
	}
	w.Header().Set("Content-Type", "application/x-ndjson")
	enc := json.NewEncoder(w)
	for _, b := range beacons {
		entry := struct {
			ID         int64           `json:"id"`
			ReceivedAt string          `json:"received_at"`
			RemoteAddr string          `json:"remote_addr"`
			Report     json.RawMessage `json:"report"`
		}{
			ID:         b.ID,
			ReceivedAt: b.ReceivedAt.UTC().Format(time.RFC3339),
			RemoteAddr: b.RemoteAddr,
			Report:     json.RawMessage(b.ReportJSON),
		}
		if err := enc.Encode(entry); err != nil {
			return
		}
	}
}

// handleDevices lists device IDs that have reported theft beacons (auth required).
func (s *server) handleDevices(w http.ResponseWriter, r *http.Request) {
	if !s.authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	devices, err := s.store.BeaconDevices()
	if err != nil {
		log.Printf("beacon devices query: %v", err)
		http.Error(w, "list error", http.StatusInternalServerError)
		return
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(devices)
}

func (s *server) routes() *http.ServeMux {
	mux := http.NewServeMux()
	mux.HandleFunc("/v1/beacon", s.handleBeacon)
	mux.HandleFunc("/v1/beacons", s.handleBeacons)
	mux.HandleFunc("/v1/devices", s.handleDevices)
	mux.HandleFunc("/v1/heartbeat", s.handleHeartbeat)
	mux.HandleFunc("/v1/config", s.handleDeviceConfig)
	mux.HandleFunc("/admin", s.handleAdmin)
	mux.HandleFunc("/admin/", s.handleAdmin)
	mux.HandleFunc("/admin/login", s.handleAdminLogin)
	mux.HandleFunc("/admin/logout", s.handleAdminLogout)
	mux.HandleFunc("/admin/api/heartbeats", s.handleAdminHeartbeats)
	mux.HandleFunc("/admin/api/ntfy/test", s.handleAdminNtfyTest)
	mux.HandleFunc("/admin/api/stops", s.handleAdminStops)
	mux.HandleFunc("/admin/api/devices", s.handleAdminDevices)
	mux.HandleFunc("/admin/api/devices/", s.handleAdminDeviceByID)
	mux.HandleFunc("/healthz", func(w http.ResponseWriter, _ *http.Request) {
		w.WriteHeader(http.StatusOK)
	})
	return mux
}

func main() {
	hashPw := flag.String("hash-password", "", "print a bcrypt hash (and base64 for .env) for ADMIN_PASSWORD_HASH and exit")
	flag.Parse()

	if *hashPw != "" {
		hash, err := bcrypt.GenerateFromPassword([]byte(*hashPw), bcrypt.DefaultCost)
		if err != nil {
			log.Fatalf("bcrypt: %v", err)
		}
		fmt.Printf("raw:    %s\n", string(hash))
		fmt.Printf("base64: %s\n", base64.StdEncoding.EncodeToString(hash))
		return
	}

	dataDir := envOr("DATA_DIR", "/data")
	dbPath := envOr("DB_PATH", filepath.Join(dataDir, "heartbeat.db"))
	homebaseToken := os.Getenv("HOMEBASE_TOKEN")

	if homebaseToken == "" {
		log.Print("WARNING: HOMEBASE_TOKEN unset — accepting unauthenticated device requests")
	}
	if err := os.MkdirAll(dataDir, 0o755); err != nil {
		log.Fatalf("data dir: %v", err)
	}
	if err := os.MkdirAll(filepath.Dir(dbPath), 0o755); err != nil {
		log.Fatalf("db dir: %v", err)
	}

	store, err := openHeartbeatStore(dbPath)
	if err != nil {
		log.Fatalf("open sqlite %s: %v", dbPath, err)
	}
	defer store.Close()

	passHash, err := parsePasswordHash(os.Getenv("ADMIN_PASSWORD_HASH"))
	if err != nil {
		log.Fatalf("ADMIN_PASSWORD_HASH: %v", err)
	}
	if len(passHash) == 0 {
		log.Print("INFO: ADMIN_PASSWORD_HASH unset — /admin UI and admin API are disabled")
	}

	ntfyCfg := NtfyConfig{
		URL:      strings.TrimSpace(os.Getenv("NTFY_URL")),
		User:     os.Getenv("NTFY_USER"),
		Pass:     os.Getenv("NTFY_PASS"),
		Token:    os.Getenv("NTFY_TOKEN"),
		Interval: parseDurationEnv("HEARTBEAT_INTERVAL", 60*time.Minute),
		Grace:    parseDurationEnv("HEARTBEAT_GRACE", 10*time.Minute),
	}
	if ntfyCfg.URL != "" {
		log.Printf("ntfy overdue alerts enabled (threshold=%s -> %s)", ntfyCfg.OverdueThreshold(), ntfyCfg.URL)
	}

	srv := &server{
		dataDir:            dataDir,
		homebaseToken:      homebaseToken,
		adminPassHash:      passHash,
		sessionSecret:      initSessionSecret(os.Getenv("SESSION_SECRET"), passHash),
		store:              store,
		ntfyCfg:            ntfyCfg,
		theftAlertCooldown: parseDurationEnv("THEFT_ALERT_COOLDOWN", 10*time.Minute),
		loginSem:           make(chan struct{}, 2),
		now:                time.Now,
	}

	startOverdueMonitor(context.Background(), store, ntfyCfg, time.Minute)

	fmt.Printf("homebase storing to %s (sqlite: %s)\n", dataDir, dbPath)
	addr := envOr("LISTEN_ADDR", ":8080")
	log.Printf("listening on %s", addr)
	log.Fatal(http.ListenAndServe(addr, srv.routes()))
}
