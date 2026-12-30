package main

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"net/url"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"golang.org/x/crypto/bcrypt"
)

func newTestServer(t *testing.T, adminPassword string, clock *time.Time) *server {
	t.Helper()
	dir := t.TempDir()
	store, err := openHeartbeatStore(filepath.Join(dir, "heartbeat.db"))
	if err != nil {
		t.Fatalf("openHeartbeatStore: %v", err)
	}
	t.Cleanup(func() { _ = store.Close() })

	var hash []byte
	if adminPassword != "" {
		hash, err = bcrypt.GenerateFromPassword([]byte(adminPassword), bcrypt.MinCost)
		if err != nil {
			t.Fatalf("bcrypt: %v", err)
		}
	}

	return &server{
		dataDir:       dir,
		homebaseToken: "secret-token",
		adminPassHash: hash,
		sessionSecret: initSessionSecret("test-session-secret", hash),
		store:         store,
		ntfyCfg: NtfyConfig{
			Interval: 60 * time.Minute,
			Grace:    10 * time.Minute,
		},
		now:      func() time.Time { return *clock },
		loginSem: make(chan struct{}, 2),
	}
}

func TestHeartbeatEndpoint(t *testing.T) {
	now := time.Date(2026, 12, 29, 12, 0, 0, 0, time.UTC)
	srv := newTestServer(t, "", &now)
	h := srv.routes()

	// Unauthenticated request rejected.
	req := httptest.NewRequest(http.MethodPost, "/v1/heartbeat", nil)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusUnauthorized {
		t.Fatalf("expected 401, got %d", rec.Code)
	}

	// Empty body accepted.
	req = httptest.NewRequest(http.MethodPost, "/v1/heartbeat", nil)
	req.Header.Set("Authorization", "Bearer secret-token")
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusNoContent {
		t.Fatalf("expected 204 for empty body, got %d", rec.Code)
	}

	// JSON body with device accepted.
	now = now.Add(time.Hour)
	req = httptest.NewRequest(http.MethodPost, "/v1/heartbeat", strings.NewReader(`{"device":"aa:bb:cc:dd:ee:ff"}`))
	req.Header.Set("Authorization", "Bearer secret-token")
	req.Header.Set("X-Forwarded-For", "203.0.113.5")
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusNoContent {
		t.Fatalf("expected 204 for json body, got %d", rec.Code)
	}

	pings, err := srv.store.Recent(10)
	if err != nil {
		t.Fatalf("Recent: %v", err)
	}
	if len(pings) != 2 {
		t.Fatalf("expected 2 pings, got %d", len(pings))
	}
	if pings[0].Device != "aa:bb:cc:dd:ee:ff" || pings[0].RemoteAddr != "203.0.113.5" {
		t.Fatalf("unexpected latest ping: %+v", pings[0])
	}
	if pings[1].Device != "" {
		t.Fatalf("expected empty device for first ping, got %q", pings[1].Device)
	}
}

func TestParsePasswordHash(t *testing.T) {
	raw, err := bcrypt.GenerateFromPassword([]byte("hunter2"), bcrypt.MinCost)
	if err != nil {
		t.Fatal(err)
	}
	got, err := parsePasswordHash(string(raw))
	if err != nil || string(got) != string(raw) {
		t.Fatalf("raw bcrypt failed: got=%q err=%v", got, err)
	}

	b64 := base64.StdEncoding.EncodeToString(raw)
	got, err = parsePasswordHash(b64)
	if err != nil || string(got) != string(raw) {
		t.Fatalf("base64 bcrypt failed: got=%q err=%v", got, err)
	}

	if got, err := parsePasswordHash(""); err != nil || got != nil {
		t.Fatalf("empty hash should disable admin: got=%q err=%v", got, err)
	}

	if _, err := parsePasswordHash("not-a-bcrypt-hash"); err == nil {
		t.Fatal("expected error for invalid hash")
	}
}

func TestAdminAuthAndLast24Pings(t *testing.T) {
	now := time.Date(2026, 12, 29, 15, 0, 0, 0, time.UTC)
	srv := newTestServer(t, "s3cr3t!", &now)
	h := srv.routes()

	// Seed 26 pings spaced 1 hour apart (oldest at -26h, newest at -1h).
	for i := 26; i >= 1; i-- {
		ts := now.Add(-time.Duration(i) * time.Hour)
		if _, err := srv.store.Record(ts, "aa:bb:cc:dd:ee:ff", "192.0.2.1"); err != nil {
			t.Fatalf("seed record: %v", err)
		}
	}

	// Unauthenticated GET /admin shows login form.
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/admin", nil))
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), "Anmelden") {
		t.Fatalf("expected login page, got %d", rec.Code)
	}

	// Unauthenticated GET /admin/api/heartbeats returns 401.
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/admin/api/heartbeats", nil))
	if rec.Code != http.StatusUnauthorized {
		t.Fatalf("expected 401 on unauthenticated heartbeats API, got %d", rec.Code)
	}

	// Wrong password fails with 401.
	form := url.Values{"password": {"wrong"}}.Encode()
	req := httptest.NewRequest(http.MethodPost, "/admin/login", strings.NewReader(form))
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusUnauthorized {
		t.Fatalf("expected 401 on wrong password, got %d", rec.Code)
	}

	// Right password redirects to /admin with session cookie.
	form = url.Values{"password": {"s3cr3t!"}}.Encode()
	req = httptest.NewRequest(http.MethodPost, "/admin/login", strings.NewReader(form))
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusSeeOther {
		t.Fatalf("expected 303 on login, got %d", rec.Code)
	}
	cookies := rec.Result().Cookies()
	if len(cookies) == 0 || cookies[0].Name != sessionCookieName {
		t.Fatalf("expected session cookie, got %+v", cookies)
	}

	// Authenticated GET /admin renders the unified admin SPA.
	req = httptest.NewRequest(http.MethodGet, "/admin", nil)
	req.AddCookie(cookies[0])
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK {
		t.Fatalf("expected 200 on dashboard, got %d", rec.Code)
	}
	if !strings.Contains(rec.Body.String(), "Akku-Heartbeat") {
		t.Fatalf("expected heartbeat section in admin UI")
	}

	// Authenticated GET /admin/api/heartbeats returns online status and exactly 24 pings.
	req = httptest.NewRequest(http.MethodGet, "/admin/api/heartbeats", nil)
	req.AddCookie(cookies[0])
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK {
		t.Fatalf("expected 200 on heartbeats API, got %d", rec.Code)
	}
	var hb heartbeatsResponse
	if err := json.NewDecoder(rec.Body).Decode(&hb); err != nil {
		t.Fatalf("decode heartbeats: %v", err)
	}
	if hb.Status != "online" {
		t.Fatalf("expected status=online, got %q", hb.Status)
	}
	if len(hb.Pings) != 24 {
		t.Fatalf("expected 24 pings, got %d", len(hb.Pings))
	}

	// Logout clears cookie.
	req = httptest.NewRequest(http.MethodPost, "/admin/logout", nil)
	req.AddCookie(cookies[0])
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusSeeOther {
		t.Fatalf("expected 303 on logout, got %d", rec.Code)
	}

	// Rotating ADMIN_PASSWORD_HASH with the same SESSION_SECRET invalidates old cookies.
	newHash, err := bcrypt.GenerateFromPassword([]byte("new-password"), bcrypt.MinCost)
	if err != nil {
		t.Fatal(err)
	}
	srv.adminPassHash = newHash
	srv.sessionSecret = initSessionSecret("test-session-secret", newHash)
	req = httptest.NewRequest(http.MethodGet, "/admin", nil)
	req.AddCookie(cookies[0])
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if !strings.Contains(rec.Body.String(), "Anmelden") {
		t.Fatalf("expected old session cookie to be rejected after password rotation")
	}
}

func TestAdminDisabledWhenNoHash(t *testing.T) {
	now := time.Now().UTC()
	srv := newTestServer(t, "", &now)
	rec := httptest.NewRecorder()
	srv.routes().ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/admin", nil))
	if rec.Code != http.StatusServiceUnavailable {
		t.Fatalf("expected 503 when ADMIN_PASSWORD_HASH unset, got %d", rec.Code)
	}
}

func TestOverdueNtfyNotification(t *testing.T) {
	var (
		mu       sync.Mutex
		requests []struct {
			Auth  string
			Title string
			Body  string
		}
	)
	ntfySrv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(r.Body)
		mu.Lock()
		requests = append(requests, struct {
			Auth  string
			Title string
			Body  string
		}{
			Auth:  r.Header.Get("Authorization"),
			Title: r.Header.Get("Title"),
			Body:  string(b),
		})
		mu.Unlock()
		w.WriteHeader(http.StatusOK)
	}))
	defer ntfySrv.Close()

	base := time.Date(2026, 12, 29, 10, 0, 0, 0, time.UTC)
	srv := newTestServer(t, "", &base)
	cfg := NtfyConfig{
		URL:        ntfySrv.URL + "/oeffi",
		Token:      "tk_test",
		Interval:   60 * time.Minute,
		Grace:      10 * time.Minute,
		HTTPClient: ntfySrv.Client(),
	}

	// No pings yet -> no alert.
	sent, err := checkOverdue(context.Background(), srv.store, cfg, base)
	if err != nil || sent {
		t.Fatalf("expected no alert with empty DB, got sent=%v err=%v", sent, err)
	}

	// Record a ping at 10:00.
	if _, err := srv.store.Record(base, "aa:bb:cc:dd:ee:ff", "192.0.2.1"); err != nil {
		t.Fatal(err)
	}

	// At 11:09 (69m elapsed, within 60m+10m) -> no alert.
	sent, err = checkOverdue(context.Background(), srv.store, cfg, base.Add(69*time.Minute))
	if err != nil || sent {
		t.Fatalf("expected no alert at 69m, got sent=%v err=%v", sent, err)
	}

	// At 11:11 (71m elapsed, >10m overdue) -> sends 1 alert.
	sent, err = checkOverdue(context.Background(), srv.store, cfg, base.Add(71*time.Minute))
	if err != nil || !sent {
		t.Fatalf("expected alert at 71m, got sent=%v err=%v", sent, err)
	}

	// At 11:15 (still overdue, same last heartbeat) -> no duplicate alert.
	sent, err = checkOverdue(context.Background(), srv.store, cfg, base.Add(75*time.Minute))
	if err != nil || sent {
		t.Fatalf("expected no duplicate alert, got sent=%v err=%v", sent, err)
	}

	// Device comes back online at 12:00, then goes silent again -> alerts again at 13:15.
	if _, err := srv.store.Record(base.Add(2*time.Hour), "aa:bb:cc:dd:ee:ff", "192.0.2.1"); err != nil {
		t.Fatal(err)
	}
	sent, err = checkOverdue(context.Background(), srv.store, cfg, base.Add(3*time.Hour+15*time.Minute))
	if err != nil || !sent {
		t.Fatalf("expected second alert for new outage, got sent=%v err=%v", sent, err)
	}

	mu.Lock()
	defer mu.Unlock()
	if len(requests) != 2 {
		t.Fatalf("expected 2 ntfy requests, got %d", len(requests))
	}
	if requests[0].Auth != "Bearer tk_test" || requests[0].Title != "Öffi Display offline" {
		t.Fatalf("unexpected ntfy headers: %+v", requests[0])
	}
}

func TestNtfyBasicAuth(t *testing.T) {
	var gotUser, gotPass string
	var ok bool
	ntfySrv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		gotUser, gotPass, ok = r.BasicAuth()
		w.WriteHeader(http.StatusOK)
	}))
	defer ntfySrv.Close()

	cfg := NtfyConfig{
		URL:        ntfySrv.URL + "/oeffi",
		User:       "jakob",
		Pass:       "my-ntfy-pass",
		HTTPClient: ntfySrv.Client(),
	}
	if err := sendNtfyNotification(context.Background(), cfg, "Test", "Body"); err != nil {
		t.Fatalf("sendNtfyNotification: %v", err)
	}
	if !ok || gotUser != "jakob" || gotPass != "my-ntfy-pass" {
		t.Fatalf("expected basic auth jakob/my-ntfy-pass, got ok=%v user=%q pass=%q", ok, gotUser, gotPass)
	}
}

func TestTheftBeaconSQLiteTimeline(t *testing.T) {
	now := time.Date(2026, 12, 29, 14, 0, 0, 0, time.UTC)
	srv := newTestServer(t, "", &now)
	ts := httptest.NewServer(srv.routes())
	defer ts.Close()

	// POST two theft beacons at different timestamps for the same device.
	body1 := `{"device":"aa:bb:cc:dd:ee:ff","wifis":[{"bssid":"00:11:22:33:44:55","rssi":-60}]}`
	req, _ := http.NewRequest(http.MethodPost, ts.URL+"/v1/beacon", strings.NewReader(body1))
	req.Header.Set("Authorization", "Bearer "+srv.homebaseToken)
	req.Header.Set("X-Forwarded-For", "198.51.100.10")
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusNoContent {
		t.Fatalf("expected 204 for beacon 1, got %d", resp.StatusCode)
	}

	now = now.Add(5 * time.Minute)
	body2 := `{"device":"aa:bb:cc:dd:ee:ff","wifis":[{"bssid":"66:77:88:99:aa:bb","rssi":-72},{"bssid":"cc:dd:ee:ff:00:11","rssi":-81}]}`
	req2, _ := http.NewRequest(http.MethodPost, ts.URL+"/v1/beacon", strings.NewReader(body2))
	req2.Header.Set("Authorization", "Bearer "+srv.homebaseToken)
	req2.Header.Set("X-Forwarded-For", "198.51.100.20")
	resp, err = http.DefaultClient.Do(req2)
	if err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusNoContent {
		t.Fatalf("expected 204 for beacon 2, got %d", resp.StatusCode)
	}

	// Verify SQLite timeline rows directly.
	beacons, err := srv.store.BeaconsForDevice("aa:bb:cc:dd:ee:ff")
	if err != nil {
		t.Fatal(err)
	}
	if len(beacons) != 2 {
		t.Fatalf("expected 2 theft beacons in SQLite, got %d", len(beacons))
	}
	if beacons[0].WifiCount != 1 || beacons[0].RemoteAddr != "198.51.100.10" {
		t.Fatalf("unexpected beacon[0]: %+v", beacons[0])
	}
	if beacons[1].WifiCount != 2 || beacons[1].RemoteAddr != "198.51.100.20" || !beacons[1].ReceivedAt.After(beacons[0].ReceivedAt) {
		t.Fatalf("unexpected beacon[1]: %+v", beacons[1])
	}

	// GET /v1/devices lists the device.
	devReq, _ := http.NewRequest(http.MethodGet, ts.URL+"/v1/devices", nil)
	devReq.Header.Set("Authorization", "Bearer "+srv.homebaseToken)
	resp, err = http.DefaultClient.Do(devReq)
	if err != nil {
		t.Fatal(err)
	}
	var devs []string
	_ = json.NewDecoder(resp.Body).Decode(&devs)
	resp.Body.Close()
	if len(devs) != 1 || devs[0] != "aa:bb:cc:dd:ee:ff" {
		t.Fatalf("expected [aa:bb:cc:dd:ee:ff], got %v", devs)
	}

	// GET /v1/beacons?device=... returns chronological NDJSON timeline.
	listReq, _ := http.NewRequest(http.MethodGet, ts.URL+"/v1/beacons?device=aa:bb:cc:dd:ee:ff", nil)
	listReq.Header.Set("Authorization", "Bearer "+srv.homebaseToken)
	resp, err = http.DefaultClient.Do(listReq)
	if err != nil {
		t.Fatal(err)
	}
	raw, _ := io.ReadAll(resp.Body)
	resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200 on /v1/beacons, got %d", resp.StatusCode)
	}
	lines := strings.Split(strings.TrimSpace(string(raw)), "\n")
	if len(lines) != 2 {
		t.Fatalf("expected 2 NDJSON lines, got %d: %s", len(lines), string(raw))
	}
	if !strings.Contains(lines[0], "198.51.100.10") || !strings.Contains(lines[1], "198.51.100.20") {
		t.Fatalf("unexpected NDJSON timeline: %s", string(raw))
	}
}

func TestAdminNtfyTestEndpoint(t *testing.T) {
	now := time.Date(2026, 12, 30, 12, 0, 0, 0, time.UTC)
	srv := newTestServer(t, "adminpw", &now)
	h := srv.routes()

	// Helper to log in and get session cookie.
	form := url.Values{"password": {"adminpw"}}.Encode()
	loginReq := httptest.NewRequest(http.MethodPost, "/admin/login", strings.NewReader(form))
	loginReq.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	loginRec := httptest.NewRecorder()
	h.ServeHTTP(loginRec, loginReq)
	if loginRec.Code != http.StatusSeeOther {
		t.Fatalf("expected 303 on login, got %d", loginRec.Code)
	}
	cookie := loginRec.Result().Cookies()[0]

	// Unauthenticated request rejected with 401.
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"battery"}`)))
	if rec.Code != http.StatusUnauthorized {
		t.Fatalf("expected 401 unauthenticated, got %d", rec.Code)
	}

	// Unconfigured NTFY_URL returns 400.
	req := httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"battery"}`))
	req.AddCookie(cookie)
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("expected 400 when NTFY_URL unset, got %d", rec.Code)
	}

	type captured struct {
		title    string
		priority string
		tags     string
		auth     string
		body     string
	}
	var mu sync.Mutex
	var got []captured
	upstreamStatus := http.StatusOK
	ntfySrv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(r.Body)
		mu.Lock()
		got = append(got, captured{
			title:    r.Header.Get("Title"),
			priority: r.Header.Get("Priority"),
			tags:     r.Header.Get("Tags"),
			auth:     r.Header.Get("Authorization"),
			body:     string(b),
		})
		status := upstreamStatus
		mu.Unlock()
		w.WriteHeader(status)
	}))
	defer ntfySrv.Close()

	srv.ntfyCfg.URL = ntfySrv.URL + "/oeffi"
	srv.ntfyCfg.Token = "tok123"
	srv.ntfyCfg.HTTPClient = ntfySrv.Client()

	// Unknown notification type returns 400.
	req = httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"unknown"}`))
	req.AddCookie(cookie)
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("expected 400 for unknown type, got %d", rec.Code)
	}

	// Valid notification types: battery, theft, test.
	cases := []struct {
		kind     string
		wantPrio string
		wantTags string
	}{
		{"battery", "high", "warning,battery"},
		{"theft", "urgent", "rotating_light,warning"},
		{"test", "default", "white_check_mark"},
	}
	for _, tc := range cases {
		req = httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"`+tc.kind+`"}`))
		req.AddCookie(cookie)
		rec = httptest.NewRecorder()
		h.ServeHTTP(rec, req)
		if rec.Code != http.StatusOK {
			t.Fatalf("type %s: expected 200, got %d (%s)", tc.kind, rec.Code, rec.Body.String())
		}
		var resp struct {
			OK    bool   `json:"ok"`
			Type  string `json:"type"`
			Title string `json:"title"`
		}
		if err := json.NewDecoder(rec.Body).Decode(&resp); err != nil {
			t.Fatalf("type %s: decode response: %v", tc.kind, err)
		}
		if !resp.OK || resp.Type != tc.kind || !strings.HasPrefix(resp.Title, "[TEST]") {
			t.Fatalf("type %s: unexpected response %+v", tc.kind, resp)
		}
	}

	mu.Lock()
	if len(got) != 3 {
		mu.Unlock()
		t.Fatalf("expected 3 ntfy requests, got %d", len(got))
	}
	for i, tc := range cases {
		if got[i].priority != tc.wantPrio || got[i].tags != tc.wantTags || got[i].auth != "Bearer tok123" {
			mu.Unlock()
			t.Fatalf("case %s: unexpected ntfy request %+v", tc.kind, got[i])
		}
	}
	upstreamStatus = http.StatusInternalServerError
	mu.Unlock()

	// Upstream ntfy failure returns 502.
	req = httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"test"}`))
	req.AddCookie(cookie)
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadGateway {
		t.Fatalf("expected 502 on ntfy upstream error, got %d", rec.Code)
	}

	// Upstream 301 redirect must not be followed as a GET (returns 502),
	// whereas a 308 redirect preserving POST should succeed.
	var permGotMethod, permGotBody string
	redirSrv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch r.URL.Path {
		case "/old301":
			http.Redirect(w, r, "/dest", http.StatusMovedPermanently)
		case "/old308":
			http.Redirect(w, r, "/dest", http.StatusPermanentRedirect)
		case "/dest":
			b, _ := io.ReadAll(r.Body)
			permGotMethod = r.Method
			permGotBody = string(b)
			w.WriteHeader(http.StatusOK)
		default:
			w.WriteHeader(http.StatusNotFound)
		}
	}))
	defer redirSrv.Close()

	srv.ntfyCfg.URL = redirSrv.URL + "/old301"
	srv.ntfyCfg.HTTPClient = redirSrv.Client()
	req = httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"test"}`))
	req.AddCookie(cookie)
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadGateway {
		t.Fatalf("expected 502 on ntfy 301 redirect, got %d", rec.Code)
	}

	srv.ntfyCfg.URL = redirSrv.URL + "/old308"
	req = httptest.NewRequest(http.MethodPost, "/admin/api/ntfy/test", strings.NewReader(`{"type":"test"}`))
	req.AddCookie(cookie)
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK {
		t.Fatalf("expected 200 on ntfy 308 redirect, got %d (%s)", rec.Code, rec.Body.String())
	}
	if permGotMethod != http.MethodPost || permGotBody == "" {
		t.Fatalf("expected POST with body after 308, got method=%q body=%q", permGotMethod, permGotBody)
	}
}

func TestTheftBeaconAutomaticNtfyAlert(t *testing.T) {
	now := time.Date(2026, 12, 30, 18, 0, 0, 0, time.UTC)
	srv := newTestServer(t, "", &now)
	srv.theftAlertCooldown = 10 * time.Minute

	type alert struct {
		title    string
		priority string
		tags     string
		body     string
	}
	alerts := make(chan alert, 8)
	var mu sync.Mutex
	upstreamStatus := http.StatusOK
	ntfySrv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(r.Body)
		mu.Lock()
		st := upstreamStatus
		mu.Unlock()
		alerts <- alert{
			title:    r.Header.Get("Title"),
			priority: r.Header.Get("Priority"),
			tags:     r.Header.Get("Tags"),
			body:     string(b),
		}
		w.WriteHeader(st)
	}))
	defer ntfySrv.Close()

	srv.ntfyCfg.URL = ntfySrv.URL + "/oeffi"
	srv.ntfyCfg.HTTPClient = ntfySrv.Client()
	h := srv.routes()

	postBeacon := func(ip string, wifis string) {
		t.Helper()
		body := `{"device":"aa:bb:cc:dd:ee:ff","wifis":[` + wifis + `]}`
		req := httptest.NewRequest(http.MethodPost, "/v1/beacon", strings.NewReader(body))
		req.Header.Set("Authorization", "Bearer "+srv.homebaseToken)
		req.Header.Set("X-Forwarded-For", ip)
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, req)
		if rec.Code != http.StatusNoContent {
			t.Fatalf("expected 204, got %d", rec.Code)
		}
	}

	waitAlert := func() alert {
		t.Helper()
		select {
		case a := <-alerts:
			return a
		case <-time.After(2 * time.Second):
			t.Fatal("timed out waiting for theft ntfy alert")
			return alert{}
		}
	}

	// 1. First beacon triggers an urgent alert immediately.
	postBeacon("198.51.100.10", `{"ssid":"Cafe","bssid":"11:22:33:44:55:66","rssi":-50,"ch":6}`)
	a := waitAlert()
	if a.title != "Öffi Display Diebstahl-Alarm" || a.priority != "urgent" || a.tags != "rotating_light,warning" {
		t.Fatalf("unexpected alert headers: %+v", a)
	}
	if !strings.Contains(a.body, "aa:bb:cc:dd:ee:ff") || !strings.Contains(a.body, "198.51.100.10") || !strings.Contains(a.body, "1 Wi-Fi") {
		t.Fatalf("unexpected alert body: %q", a.body)
	}

	// 2. Repeat beacon within cooldown from the same IP is suppressed.
	now = now.Add(2 * time.Minute)
	postBeacon("198.51.100.10", `{"ssid":"Cafe","bssid":"11:22:33:44:55:66","rssi":-50,"ch":6}`)
	select {
	case extra := <-alerts:
		t.Fatalf("expected cooldown suppression, got alert: %+v", extra)
	case <-time.After(100 * time.Millisecond):
	}

	// 3. Beacon from a new IP bypasses cooldown and alerts immediately.
	now = now.Add(1 * time.Minute)
	postBeacon("198.51.100.20", `{"ssid":"A","bssid":"aa","rssi":-40,"ch":1},{"ssid":"B","bssid":"bb","rssi":-60,"ch":11}`)
	a = waitAlert()
	if !strings.Contains(a.body, "198.51.100.20") || !strings.Contains(a.body, "2 Wi-Fi") {
		t.Fatalf("unexpected new-IP alert body: %q", a.body)
	}

	// 3b. Returning to the earlier IP within its cooldown is still suppressed.
	now = now.Add(1 * time.Minute)
	postBeacon("198.51.100.10", `{"ssid":"Cafe","bssid":"11:22:33:44:55:66","rssi":-50,"ch":6}`)
	select {
	case extra := <-alerts:
		t.Fatalf("expected cooldown suppression on return to first IP, got alert: %+v", extra)
	case <-time.After(100 * time.Millisecond):
	}

	// 4. After cooldown elapses, same IP alerts again; upstream failure still
	// returns 204 and clears cooldown so the next beacon retries.
	mu.Lock()
	upstreamStatus = http.StatusInternalServerError
	mu.Unlock()
	now = now.Add(11 * time.Minute)
	postBeacon("198.51.100.20", `{"ssid":"A","bssid":"aa","rssi":-40,"ch":1}`)
	_ = waitAlert()
	// Give the goroutine a moment to revert cooldown state on 500.
	time.Sleep(50 * time.Millisecond)

	mu.Lock()
	upstreamStatus = http.StatusOK
	mu.Unlock()
	now = now.Add(1 * time.Minute)
	postBeacon("198.51.100.20", `{"ssid":"A","bssid":"aa","rssi":-40,"ch":1}`)
	a = waitAlert()
	if !strings.Contains(a.body, "198.51.100.20") {
		t.Fatalf("expected retry alert after failed ntfy, got %+v", a)
	}
}
