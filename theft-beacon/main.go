// theft-beacon receives Wi-Fi scan beacons (stolen mode) and hourly liveness
// heartbeats from the Öffi Display battery variant.
//
// Env:
//   LISTEN_ADDR         listen address                         (default ":8080")
//   DATA_DIR            where JSONL beacons & SQLite DB go     (default "/data")
//   DB_PATH             SQLite DB path                         (default "<DATA_DIR>/heartbeat.db")
//   HOMEBASE_TOKEN      shared bearer token for /v1/* routes (falls back to BEACON_TOKEN)
//   ADMIN_PASSWORD_HASH bcrypt hash (or base64 bcrypt) for /admin login
//   SESSION_SECRET      optional HMAC key for /admin session cookies
//   HEARTBEAT_INTERVAL  expected heartbeat period              (default "60m")
//   HEARTBEAT_GRACE     overdue grace before ntfy alert        (default "10m")
//   NTFY_URL            ntfy topic URL for overdue alerts      (e.g. "https://ntfy.example.com/oeffi")
//   NTFY_TOKEN          optional Bearer token for ntfy
//   NTFY_USER           optional Basic auth user for ntfy
//   NTFY_PASS           optional Basic auth password for ntfy
package main

import (
	"context"
	"crypto/subtle"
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

type server struct {
	dataDir        string
	beaconToken    string
	adminPassHash  []byte
	sessionSecret  []byte
	store          *HeartbeatStore
	ntfyCfg        NtfyConfig
	filesMu        sync.Mutex // serializes beacon JSONL appends
	now            func() time.Time
	loginFailDelay time.Duration
	loginSem       chan struct{}
}

func envOr(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
}

func envDuration(key string, fallback time.Duration) time.Duration {
	v := os.Getenv(key)
	if v == "" {
		return fallback
	}
	d, err := time.ParseDuration(v)
	if err != nil || d <= 0 {
		log.Fatalf("invalid %s=%q: must be a positive Go duration (e.g. 60m, 10m)", key, v)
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
	if s.beaconToken == "" {
		return true
	}
	expected := "Bearer " + s.beaconToken
	got := r.Header.Get("Authorization")
	return subtle.ConstantTimeCompare([]byte(got), []byte(expected)) == 1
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

	entry := map[string]any{
		"received_at": s.now().UTC().Format(time.RFC3339),
		"remote_addr": clientIP(r),
		"report":      rep,
	}
	line, err := json.Marshal(entry)
	if err != nil {
		http.Error(w, "encode error", http.StatusInternalServerError)
		return
	}

	s.filesMu.Lock()
	defer s.filesMu.Unlock()
	path := filepath.Join(s.dataDir, device+".jsonl")
	f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o644)
	if err != nil {
		log.Printf("open %s: %v", path, err)
		http.Error(w, "store error", http.StatusInternalServerError)
		return
	}
	defer f.Close()
	if _, err := f.Write(append(line, '\n')); err != nil {
		http.Error(w, "store error", http.StatusInternalServerError)
		return
	}

	log.Printf("beacon from %s via %s: %d wifis", device, clientIP(r), len(wifiCount))
	// 204 is load-bearing: the device treats exactly 204 as "delivered";
	// captive portals answering 200 must not count.
	w.WriteHeader(http.StatusNoContent)
}

// handleBeacons dumps the stored JSONL for ?device=<mac> (auth required).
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
	f, err := os.Open(filepath.Join(s.dataDir, device+".jsonl"))
	if err != nil {
		http.Error(w, "no beacons for device", http.StatusNotFound)
		return
	}
	defer f.Close()
	w.Header().Set("Content-Type", "application/x-ndjson")
	_, _ = io.Copy(w, f)
}

// handleDevices lists device IDs that have reported (auth required).
func (s *server) handleDevices(w http.ResponseWriter, r *http.Request) {
	if !s.authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	entries, err := os.ReadDir(s.dataDir)
	if err != nil {
		http.Error(w, "list error", http.StatusInternalServerError)
		return
	}
	var devices []string
	for _, e := range entries {
		if strings.HasSuffix(e.Name(), ".jsonl") {
			devices = append(devices, strings.TrimSuffix(e.Name(), ".jsonl"))
		}
	}
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(devices)
}

// handleHeartbeat records a liveness ping in SQLite (auth required).
// The request body is optional; if JSON with a valid "device" string is sent,
// it is stored alongside the timestamp and client IP.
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
	var payload struct {
		Device string `json:"device"`
	}
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, maxBodyBytes))
	if err := dec.Decode(&payload); err != nil && !errors.Is(err, io.EOF) {
		http.Error(w, "bad heartbeat", http.StatusBadRequest)
		return
	}
	if payload.Device != "" && deviceRe.MatchString(payload.Device) {
		device = payload.Device
	}

	ip := clientIP(r)
	if _, err := s.store.Record(s.now().UTC(), device, ip); err != nil {
		log.Printf("heartbeat store error: %v", err)
		http.Error(w, "store error", http.StatusInternalServerError)
		return
	}
	log.Printf("heartbeat from %q via %s", device, ip)
	w.WriteHeader(http.StatusNoContent)
}

func (s *server) routes() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("/v1/beacon", s.handleBeacon)
	mux.HandleFunc("/v1/beacons", s.handleBeacons)
	mux.HandleFunc("/v1/devices", s.handleDevices)
	mux.HandleFunc("/v1/heartbeat", s.handleHeartbeat)
	mux.HandleFunc("/admin", s.handleAdmin)
	mux.HandleFunc("/admin/login", s.handleAdminLogin)
	mux.HandleFunc("/admin/logout", s.handleAdminLogout)
	mux.HandleFunc("/healthz", func(w http.ResponseWriter, _ *http.Request) {
		w.WriteHeader(http.StatusOK)
	})
	return mux
}

func runHashPassword(args []string) {
	var pw string
	if len(args) > 0 {
		pw = args[0]
	} else {
		raw, err := io.ReadAll(os.Stdin)
		if err != nil {
			log.Fatalf("read stdin: %v", err)
		}
		pw = strings.TrimRight(string(raw), "\r\n")
	}
	if pw == "" {
		log.Fatal("usage: theft-beacon -hash-password <password>  (or pipe password on stdin)")
	}
	hash, err := bcrypt.GenerateFromPassword([]byte(pw), bcrypt.DefaultCost)
	if err != nil {
		log.Fatalf("bcrypt: %v", err)
	}
	fmt.Println(string(hash))
}

func main() {
	hashPw := flag.Bool("hash-password", false, "generate a bcrypt hash for ADMIN_PASSWORD_HASH and exit")
	flag.Parse()
	if *hashPw {
		runHashPassword(flag.Args())
		return
	}

	dataDir := envOr("DATA_DIR", "/data")
	dbPath := envOr("DB_PATH", filepath.Join(dataDir, "heartbeat.db"))
	beaconToken := envOr("HOMEBASE_TOKEN", os.Getenv("BEACON_TOKEN"))

	if beaconToken == "" {
		log.Print("WARNING: HOMEBASE_TOKEN unset — accepting unauthenticated beacons and heartbeats")
	}
	if err := os.MkdirAll(dataDir, 0o755); err != nil {
		log.Fatalf("data dir: %v", err)
	}

	adminPassHash, err := parsePasswordHash(os.Getenv("ADMIN_PASSWORD_HASH"))
	if err != nil {
		log.Fatal(err)
	}
	if len(adminPassHash) == 0 {
		log.Print("ADMIN_PASSWORD_HASH unset — /admin disabled")
	}

	store, err := openHeartbeatStore(dbPath)
	if err != nil {
		log.Fatalf("heartbeat store: %v", err)
	}
	defer store.Close()

	ntfyCfg := NtfyConfig{
		URL:      os.Getenv("NTFY_URL"),
		Token:    os.Getenv("NTFY_TOKEN"),
		User:     os.Getenv("NTFY_USER"),
		Pass:     os.Getenv("NTFY_PASS"),
		Interval: envDuration("HEARTBEAT_INTERVAL", 60*time.Minute),
		Grace:    envDuration("HEARTBEAT_GRACE", 10*time.Minute),
	}

	srv := &server{
		dataDir:        dataDir,
		beaconToken:    beaconToken,
		adminPassHash:  adminPassHash,
		sessionSecret:  initSessionSecret(os.Getenv("SESSION_SECRET"), adminPassHash),
		store:          store,
		ntfyCfg:        ntfyCfg,
		now:            func() time.Time { return time.Now().UTC() },
		loginFailDelay: 500 * time.Millisecond,
		loginSem:       make(chan struct{}, 2),
	}

	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	startOverdueMonitor(ctx, store, ntfyCfg, time.Minute)

	fmt.Printf("theft-beacon storing beacons to %s and heartbeats to %s\n", dataDir, dbPath)
	addr := envOr("LISTEN_ADDR", ":8080")
	log.Printf("listening on %s", addr)
	log.Fatal(http.ListenAndServe(addr, srv.routes()))
}
