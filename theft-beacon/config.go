package main

import (
	"crypto/sha256"
	"crypto/subtle"
	_ "embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"sync"
	"time"
)

//go:embed admin.html
var adminHTML []byte

//go:embed stops.json.gz
var stopsJSONGz []byte

var (
	adminPassword = os.Getenv("ADMIN_PASSWORD")
	uuidRe        = regexp.MustCompile(`^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$`)
	digitsRe      = regexp.MustCompile(`^[0-9]+$`)
	configsMu     sync.Mutex
)

type DirectionFilter struct {
	LineID      string `json:"lineId"`
	DirectionID string `json:"directionId"`
	RBL         string `json:"rbl,omitempty"`
}

type StopConfig struct {
	StopID     string            `json:"stopId"`
	Directions []DirectionFilter `json:"directions"`
}

type QuietTime struct {
	StartMin    int `json:"startMin"`
	EndMin      int `json:"endMin"`
	IntervalMin int `json:"intervalMin"`
}

type RemoteConfig struct {
	Stops           []StopConfig `json:"stops"`
	DisplayMode     string       `json:"displayMode"`
	DisplayRotation int          `json:"displayRotation"`
	QuietTime       QuietTime    `json:"quietTime"`
	FineRefreshSec  int          `json:"fineRefreshSec"`
}

type DeviceRecord struct {
	UUID            string       `json:"uuid"`
	SecretHash      string       `json:"secretHash"`
	Name            string       `json:"name,omitempty"`
	Variant         string       `json:"variant,omitempty"`
	FirmwareVersion string       `json:"firmwareVersion,omitempty"`
	LastSeen        string       `json:"lastSeen,omitempty"`
	UpdatedAt       string       `json:"updatedAt,omitempty"`
	Config          RemoteConfig `json:"config"`
}

// DeviceView is returned to the admin UI — never exposes SecretHash.
type DeviceView struct {
	UUID            string       `json:"uuid"`
	Name            string       `json:"name"`
	Variant         string       `json:"variant"`
	FirmwareVersion string       `json:"firmwareVersion"`
	LastSeen        string       `json:"lastSeen"`
	UpdatedAt       string       `json:"updatedAt"`
	Config          RemoteConfig `json:"config"`
}

func toDeviceView(r DeviceRecord) DeviceView {
	return DeviceView{
		UUID:            r.UUID,
		Name:            r.Name,
		Variant:         r.Variant,
		FirmwareVersion: r.FirmwareVersion,
		LastSeen:        r.LastSeen,
		UpdatedAt:       r.UpdatedAt,
		Config:          r.Config,
	}
}

func clampInt(v, lo, hi int) int {
	if v < lo {
		return lo
	}
	if v > hi {
		return hi
	}
	return v
}

func normalizeConfig(in RemoteConfig) RemoteConfig {
	out := RemoteConfig{
		Stops:           make([]StopConfig, 0, len(in.Stops)),
		DisplayMode:     "two_lines",
		DisplayRotation: 0,
		QuietTime: QuietTime{
			StartMin:    clampInt(in.QuietTime.StartMin, 0, 1439),
			EndMin:      clampInt(in.QuietTime.EndMin, 0, 1439),
			IntervalMin: clampInt(in.QuietTime.IntervalMin, 1, 240),
		},
		FineRefreshSec: clampInt(in.FineRefreshSec, 5, 60),
	}

	switch in.DisplayMode {
	case "two_lines", "one_line", "two_lines_all":
		out.DisplayMode = in.DisplayMode
	}

	if in.DisplayRotation >= 0 && in.DisplayRotation <= 3 {
		out.DisplayRotation = in.DisplayRotation
	}

	for _, s := range in.Stops {
		if !digitsRe.MatchString(s.StopID) {
			continue
		}
		sc := StopConfig{
			StopID:     s.StopID,
			Directions: make([]DirectionFilter, 0, len(s.Directions)),
		}
		for _, d := range s.Directions {
			if !digitsRe.MatchString(d.LineID) || !digitsRe.MatchString(d.DirectionID) {
				continue
			}
			rbl := ""
			if d.RBL != "" && digitsRe.MatchString(d.RBL) {
				rbl = d.RBL
			}
			sc.Directions = append(sc.Directions, DirectionFilter{
				LineID:      d.LineID,
				DirectionID: d.DirectionID,
				RBL:         rbl,
			})
		}
		out.Stops = append(out.Stops, sc)
	}

	return out
}

func sha256Hex(secret string) string {
	sum := sha256.Sum256([]byte(secret))
	return hex.EncodeToString(sum[:])
}

func secretMatches(recordHash, providedSecret string) bool {
	if recordHash == "" || providedSecret == "" {
		return false
	}
	got := sha256Hex(providedSecret)
	return subtle.ConstantTimeCompare([]byte(recordHash), []byte(got)) == 1
}

func configsDir() string {
	return filepath.Join(dataDir, "configs")
}

func configPath(uuid string) string {
	return filepath.Join(configsDir(), uuid+".json")
}

func loadDeviceRecordLocked(uuid string) (DeviceRecord, bool, error) {
	var rec DeviceRecord
	data, err := os.ReadFile(configPath(uuid))
	if err != nil {
		if errors.Is(err, os.ErrNotExist) {
			return rec, false, nil
		}
		return rec, false, err
	}
	if err := json.Unmarshal(data, &rec); err != nil {
		return rec, false, err
	}
	rec.Config = normalizeConfig(rec.Config)
	return rec, true, nil
}

func saveDeviceRecordLocked(rec DeviceRecord) error {
	if err := os.MkdirAll(configsDir(), 0o755); err != nil {
		return err
	}
	data, err := json.MarshalIndent(rec, "", "  ")
	if err != nil {
		return err
	}
	target := configPath(rec.UUID)
	tmp := target + ".tmp"
	if err := os.WriteFile(tmp, data, 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, target)
}

func sanitizeMeta(s string, maxLen int) string {
	s = strings.TrimSpace(s)
	if len(s) > maxLen {
		s = s[:maxLen]
	}
	return s
}

// handleDeviceConfig serves GET and PUT /v1/config?device=<uuid>.
// Requires BEACON_TOKEN (Bearer) + per-device X-Device-Secret (TOFU on first PUT).
func handleDeviceConfig(w http.ResponseWriter, r *http.Request) {
	if !authorized(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}

	uuid := r.URL.Query().Get("device")
	if !uuidRe.MatchString(uuid) {
		http.Error(w, "missing/bad device uuid", http.StatusBadRequest)
		return
	}

	secret := strings.TrimSpace(r.Header.Get("X-Device-Secret"))
	if len(secret) < 32 || len(secret) > 128 {
		http.Error(w, "missing/bad device secret", http.StatusUnauthorized)
		return
	}

	variant := sanitizeMeta(r.Header.Get("X-Device-Variant"), 32)
	fwVersion := sanitizeMeta(r.Header.Get("X-Firmware-Version"), 32)
	now := time.Now().UTC().Format(time.RFC3339)

	switch r.Method {
	case http.MethodGet:
		configsMu.Lock()
		defer configsMu.Unlock()

		rec, exists, err := loadDeviceRecordLocked(uuid)
		if err != nil {
			log.Printf("config read %s: %v", uuid, err)
			http.Error(w, "store error", http.StatusInternalServerError)
			return
		}
		if !exists {
			http.Error(w, "no config for device", http.StatusNotFound)
			return
		}
		if !secretMatches(rec.SecretHash, secret) {
			http.Error(w, "forbidden", http.StatusForbidden)
			return
		}

		rec.LastSeen = now
		if variant != "" {
			rec.Variant = variant
		}
		if fwVersion != "" {
			rec.FirmwareVersion = fwVersion
		}
		if err := saveDeviceRecordLocked(rec); err != nil {
			log.Printf("config touch %s: %v", uuid, err)
		}

		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(rec.Config)

	case http.MethodPut, http.MethodPost:
		var incoming RemoteConfig
		dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, maxBodyBytes))
		if err := dec.Decode(&incoming); err != nil {
			http.Error(w, "bad config json", http.StatusBadRequest)
			return
		}
		cfg := normalizeConfig(incoming)

		configsMu.Lock()
		defer configsMu.Unlock()

		rec, exists, err := loadDeviceRecordLocked(uuid)
		if err != nil {
			log.Printf("config read %s: %v", uuid, err)
			http.Error(w, "store error", http.StatusInternalServerError)
			return
		}
		if exists {
			if !secretMatches(rec.SecretHash, secret) {
				http.Error(w, "forbidden", http.StatusForbidden)
				return
			}
		} else {
			// Trust-On-First-Use: bind this UUID to the SHA-256 hash of its secret.
			rec = DeviceRecord{
				UUID:       uuid,
				SecretHash: sha256Hex(secret),
			}
			log.Printf("registered new device %s (%s v%s) via %s", uuid, variant, fwVersion, clientIP(r))
		}

		rec.Config = cfg
		rec.LastSeen = now
		rec.UpdatedAt = now
		if variant != "" {
			rec.Variant = variant
		}
		if fwVersion != "" {
			rec.FirmwareVersion = fwVersion
		}
		if err := saveDeviceRecordLocked(rec); err != nil {
			log.Printf("config write %s: %v", uuid, err)
			http.Error(w, "store error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(rec.Config)

	default:
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
	}
}

// requireAdminAuth protects the admin UI and admin API with HTTP Basic Auth
// against ADMIN_PASSWORD. Fails closed if ADMIN_PASSWORD is not configured.
func requireAdminAuth(w http.ResponseWriter, r *http.Request) bool {
	if adminPassword == "" {
		http.Error(w, "admin ui disabled: ADMIN_PASSWORD not set", http.StatusServiceUnavailable)
		return false
	}
	user, pass, ok := r.BasicAuth()
	if !ok || (user != "admin" && user != "") ||
		subtle.ConstantTimeCompare([]byte(pass), []byte(adminPassword)) != 1 {
		w.Header().Set("WWW-Authenticate", `Basic realm="Oeffi Display Admin"`)
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return false
	}
	return true
}

func handleAdminPage(w http.ResponseWriter, r *http.Request) {
	if !requireAdminAuth(w, r) {
		return
	}
	if r.Method != http.MethodGet {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	_, _ = w.Write(adminHTML)
}

func handleAdminStops(w http.ResponseWriter, r *http.Request) {
	if !requireAdminAuth(w, r) {
		return
	}
	if r.Method != http.MethodGet {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Content-Encoding", "gzip")
	w.Header().Set("Cache-Control", "max-age=3600")
	_, _ = w.Write(stopsJSONGz)
}

func handleAdminDevices(w http.ResponseWriter, r *http.Request) {
	if !requireAdminAuth(w, r) {
		return
	}
	if r.Method != http.MethodGet {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}

	configsMu.Lock()
	defer configsMu.Unlock()

	entries, err := os.ReadDir(configsDir())
	if err != nil {
		if errors.Is(err, os.ErrNotExist) {
			w.Header().Set("Content-Type", "application/json")
			_, _ = w.Write([]byte("[]"))
			return
		}
		http.Error(w, "list error", http.StatusInternalServerError)
		return
	}

	views := make([]DeviceView, 0, len(entries))
	for _, e := range entries {
		if e.IsDir() || !strings.HasSuffix(e.Name(), ".json") {
			continue
		}
		uuid := strings.TrimSuffix(e.Name(), ".json")
		if !uuidRe.MatchString(uuid) {
			continue
		}
		rec, ok, err := loadDeviceRecordLocked(uuid)
		if err != nil || !ok {
			continue
		}
		views = append(views, toDeviceView(rec))
	}

	sort.Slice(views, func(i, j int) bool {
		return views[i].LastSeen > views[j].LastSeen
	})

	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(views)
}

type adminDeviceUpdate struct {
	Name   *string       `json:"name,omitempty"`
	Config *RemoteConfig `json:"config,omitempty"`
}

func handleAdminDeviceByID(w http.ResponseWriter, r *http.Request) {
	if !requireAdminAuth(w, r) {
		return
	}
	uuid := strings.TrimPrefix(r.URL.Path, "/admin/api/devices/")
	if !uuidRe.MatchString(uuid) {
		http.Error(w, "bad device uuid", http.StatusBadRequest)
		return
	}

	switch r.Method {
	case http.MethodGet:
		configsMu.Lock()
		rec, ok, err := loadDeviceRecordLocked(uuid)
		configsMu.Unlock()
		if err != nil {
			http.Error(w, "store error", http.StatusInternalServerError)
			return
		}
		if !ok {
			http.Error(w, "device not found", http.StatusNotFound)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(toDeviceView(rec))

	case http.MethodPut:
		var upd adminDeviceUpdate
		dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, maxBodyBytes))
		if err := dec.Decode(&upd); err != nil {
			http.Error(w, "bad json", http.StatusBadRequest)
			return
		}

		configsMu.Lock()
		defer configsMu.Unlock()

		rec, ok, err := loadDeviceRecordLocked(uuid)
		if err != nil {
			http.Error(w, "store error", http.StatusInternalServerError)
			return
		}
		if !ok {
			http.Error(w, "device not found", http.StatusNotFound)
			return
		}
		if upd.Name != nil {
			rec.Name = sanitizeMeta(*upd.Name, 64)
		}
		if upd.Config != nil {
			rec.Config = normalizeConfig(*upd.Config)
		}
		rec.UpdatedAt = time.Now().UTC().Format(time.RFC3339)
		if err := saveDeviceRecordLocked(rec); err != nil {
			http.Error(w, "store error", http.StatusInternalServerError)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		_ = json.NewEncoder(w).Encode(toDeviceView(rec))

	case http.MethodDelete:
		configsMu.Lock()
		err := os.Remove(configPath(uuid))
		configsMu.Unlock()
		if err != nil {
			if errors.Is(err, os.ErrNotExist) {
				http.Error(w, "device not found", http.StatusNotFound)
				return
			}
			http.Error(w, "delete error", http.StatusInternalServerError)
			return
		}
		w.WriteHeader(http.StatusNoContent)

	default:
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
	}
}
