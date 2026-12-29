// theft-beacon receives Wi-Fi scan beacons from a stolen Öffi Display and
// appends them to per-device JSONL files for later geolocation lookup.
//
// Env:
//   LISTEN_ADDR    listen address            (default ":8080")
//   DATA_DIR       where data files go       (default "/data")
//   BEACON_TOKEN   shared bearer token; if set, device requests without
//                  "Authorization: Bearer <token>" are rejected
//   ADMIN_PASSWORD HTTP Basic Auth password for /admin and /admin/api/*
//                  (admin routes fail closed when unset)
package main

import (
	"crypto/subtle"
	"encoding/json"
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
)

const maxBodyBytes = 64 * 1024

var (
	dataDir     = envOr("DATA_DIR", "/data")
	beaconToken = os.Getenv("BEACON_TOKEN")
	deviceRe    = regexp.MustCompile(`^[0-9a-fA-F:-]{1,32}$`)
	filesMu     sync.Mutex // serializes appends; cheap at beacon rates
)

func envOr(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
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

func authorized(r *http.Request) bool {
	if beaconToken == "" {
		return true
	}
	want := "Bearer " + beaconToken
	got := r.Header.Get("Authorization")
	return subtle.ConstantTimeCompare([]byte(got), []byte(want)) == 1
}

func handleBeacon(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if !authorized(r) {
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
		"received_at": time.Now().UTC().Format(time.RFC3339),
		"remote_addr": clientIP(r),
		"report":      rep,
	}
	line, err := json.Marshal(entry)
	if err != nil {
		http.Error(w, "encode error", http.StatusInternalServerError)
		return
	}

	filesMu.Lock()
	defer filesMu.Unlock()
	path := filepath.Join(dataDir, device+".jsonl")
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
func handleBeacons(w http.ResponseWriter, r *http.Request) {
	if !authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	device := r.URL.Query().Get("device")
	if !deviceRe.MatchString(device) {
		http.Error(w, "missing/bad device param", http.StatusBadRequest)
		return
	}
	f, err := os.Open(filepath.Join(dataDir, device+".jsonl"))
	if err != nil {
		http.Error(w, "no beacons for device", http.StatusNotFound)
		return
	}
	defer f.Close()
	w.Header().Set("Content-Type", "application/x-ndjson")
	_, _ = io.Copy(w, f)
}

// handleDevices lists device IDs that have reported (auth required).
func handleDevices(w http.ResponseWriter, r *http.Request) {
	if !authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	entries, err := os.ReadDir(dataDir)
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

func newMux() *http.ServeMux {
	mux := http.NewServeMux()
	mux.HandleFunc("/v1/beacon", handleBeacon)
	mux.HandleFunc("/v1/beacons", handleBeacons)
	mux.HandleFunc("/v1/devices", handleDevices)
	mux.HandleFunc("/v1/config", handleDeviceConfig)
	mux.HandleFunc("/admin", handleAdminPage)
	mux.HandleFunc("/admin/", handleAdminPage)
	mux.HandleFunc("/admin/api/stops", handleAdminStops)
	mux.HandleFunc("/admin/api/devices", handleAdminDevices)
	mux.HandleFunc("/admin/api/devices/", handleAdminDeviceByID)
	mux.HandleFunc("/healthz", func(w http.ResponseWriter, _ *http.Request) {
		w.WriteHeader(http.StatusOK)
	})
	return mux
}

func main() {
	if beaconToken == "" {
		log.Print("WARNING: BEACON_TOKEN unset — accepting unauthenticated device requests")
	}
	if adminPassword == "" {
		log.Print("WARNING: ADMIN_PASSWORD unset — /admin UI and admin API are disabled")
	}
	if err := os.MkdirAll(dataDir, 0o755); err != nil {
		log.Fatalf("data dir: %v", err)
	}
	fmt.Printf("theft-beacon storing to %s\n", dataDir)

	addr := envOr("LISTEN_ADDR", ":8080")
	log.Printf("listening on %s", addr)
	log.Fatal(http.ListenAndServe(addr, newMux()))
}
