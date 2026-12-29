package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"net/url"
	"strings"
	"testing"
	"time"
)

func setupHTTPTestServer(t *testing.T, tok, adminPw string) *httptest.Server {
	t.Helper()
	now := time.Date(2026, 12, 29, 15, 0, 0, 0, time.UTC)
	s := newTestServer(t, adminPw, &now)
	s.homebaseToken = tok
	srv := httptest.NewServer(s.routes())
	t.Cleanup(srv.Close)
	return srv
}

func loginAdminCookie(t *testing.T, srv *httptest.Server, password string) *http.Cookie {
	t.Helper()
	client := &http.Client{
		CheckRedirect: func(*http.Request, []*http.Request) error {
			return http.ErrUseLastResponse
		},
	}
	form := url.Values{"password": {password}}.Encode()
	resp, err := client.Post(srv.URL+"/admin/login", "application/x-www-form-urlencoded", strings.NewReader(form))
	if err != nil {
		t.Fatalf("login POST: %v", err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusSeeOther {
		t.Fatalf("expected 303 on login, got %d", resp.StatusCode)
	}
	for _, c := range resp.Cookies() {
		if c.Name == sessionCookieName {
			return c
		}
	}
	t.Fatal("session cookie not set on login")
	return nil
}

func TestDeviceConfigAuthAndTOFU(t *testing.T) {
	srv := setupHTTPTestServer(t, "shared-token", "super-secret-admin")
	client := srv.Client()

	uuid := "550e8400-e29b-41d4-a716-446655440000"
	secretA := strings.Repeat("a", 64)
	secretB := strings.Repeat("b", 64)
	cfgURL := srv.URL + "/v1/config?device=" + uuid

	// 1. Missing bearer token -> 401
	req, _ := http.NewRequest(http.MethodGet, cfgURL, nil)
	req.Header.Set("X-Device-Secret", secretA)
	resp, err := client.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusUnauthorized {
		t.Fatalf("expected 401 without bearer token, got %d", resp.StatusCode)
	}

	// 2. Missing device secret -> 401
	req, _ = http.NewRequest(http.MethodGet, cfgURL, nil)
	req.Header.Set("Authorization", "Bearer shared-token")
	resp, _ = client.Do(req)
	resp.Body.Close()
	if resp.StatusCode != http.StatusUnauthorized {
		t.Fatalf("expected 401 without device secret, got %d", resp.StatusCode)
	}

	// 3. Unknown UUID GET -> 404
	req, _ = http.NewRequest(http.MethodGet, cfgURL, nil)
	req.Header.Set("Authorization", "Bearer shared-token")
	req.Header.Set("X-Device-Secret", secretA)
	resp, _ = client.Do(req)
	resp.Body.Close()
	if resp.StatusCode != http.StatusNotFound {
		t.Fatalf("expected 404 for unknown device, got %d", resp.StatusCode)
	}

	// 4. First PUT registers device (TOFU) and returns normalized config
	initialCfg := RemoteConfig{
		Stops: []StopConfig{{
			StopID: "433",
			Directions: []DirectionFilter{{
				LineID: "276", DirectionID: "1", RBL: "4111",
			}},
		}},
		DisplayMode:     "two_lines_all",
		DisplayRotation: 1,
		QuietTime:       QuietTime{StartMin: 60, EndMin: 300, IntervalMin: 15},
		FineRefreshSec:  20,
	}
	body, _ := json.Marshal(initialCfg)
	req, _ = http.NewRequest(http.MethodPut, cfgURL, bytes.NewReader(body))
	req.Header.Set("Authorization", "Bearer shared-token")
	req.Header.Set("X-Device-Secret", secretA)
	req.Header.Set("X-Device-Variant", "battery")
	req.Header.Set("X-Firmware-Version", "1.4.0")
	resp, _ = client.Do(req)
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200 on initial PUT, got %d", resp.StatusCode)
	}
	var echoed RemoteConfig
	if err := json.NewDecoder(resp.Body).Decode(&echoed); err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if echoed.DisplayRotation != 1 || echoed.FineRefreshSec != 20 || len(echoed.Stops) != 1 {
		t.Fatalf("unexpected echoed config: %+v", echoed)
	}

	// 5. Same UUID with wrong X-Device-Secret -> 403 on both GET and PUT
	req, _ = http.NewRequest(http.MethodGet, cfgURL, nil)
	req.Header.Set("Authorization", "Bearer shared-token")
	req.Header.Set("X-Device-Secret", secretB)
	resp, _ = client.Do(req)
	resp.Body.Close()
	if resp.StatusCode != http.StatusForbidden {
		t.Fatalf("expected 403 on GET with wrong secret, got %d", resp.StatusCode)
	}

	req, _ = http.NewRequest(http.MethodPut, cfgURL, bytes.NewReader(body))
	req.Header.Set("Authorization", "Bearer shared-token")
	req.Header.Set("X-Device-Secret", secretB)
	resp, _ = client.Do(req)
	resp.Body.Close()
	if resp.StatusCode != http.StatusForbidden {
		t.Fatalf("expected 403 on PUT with wrong secret, got %d", resp.StatusCode)
	}

	// 6. Correct secret GET -> 200 with stored config
	req, _ = http.NewRequest(http.MethodGet, cfgURL, nil)
	req.Header.Set("Authorization", "Bearer shared-token")
	req.Header.Set("X-Device-Secret", secretA)
	resp, _ = client.Do(req)
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200 on GET with right secret, got %d", resp.StatusCode)
	}
	resp.Body.Close()
}

func TestAdminAPIAuthAndCRUD(t *testing.T) {
	// Admin routes fail closed when ADMIN_PASSWORD_HASH is unset.
	srvDisabled := setupHTTPTestServer(t, "shared-token", "")
	resp, err := srvDisabled.Client().Get(srvDisabled.URL + "/admin/api/devices")
	if err != nil {
		t.Fatal(err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusServiceUnavailable {
		t.Fatalf("expected 503 when ADMIN_PASSWORD_HASH unset, got %d", resp.StatusCode)
	}

	// With ADMIN_PASSWORD_HASH set, HOMEBASE_TOKEN alone must NOT grant admin access.
	srv := setupHTTPTestServer(t, "shared-token", "admin-pass-123")
	client := srv.Client()

	req, _ := http.NewRequest(http.MethodGet, srv.URL+"/admin/api/devices", nil)
	req.Header.Set("Authorization", "Bearer shared-token")
	resp, _ = client.Do(req)
	resp.Body.Close()
	if resp.StatusCode != http.StatusUnauthorized {
		t.Fatalf("expected 401 when using HOMEBASE_TOKEN on admin route, got %d", resp.StatusCode)
	}

	sessionCookie := loginAdminCookie(t, srv, "admin-pass-123")

	// Register a device first
	uuid := "123e4567-e89b-42d3-a456-426614174000"
	secret := strings.Repeat("c", 64)
	putReq, _ := http.NewRequest(http.MethodPut, srv.URL+"/v1/config?device="+uuid,
		strings.NewReader(`{"stops":[],"displayMode":"two_lines","displayRotation":0,"quietTime":{"startMin":60,"endMin":300,"intervalMin":15},"fineRefreshSec":30}`))
	putReq.Header.Set("Authorization", "Bearer shared-token")
	putReq.Header.Set("X-Device-Secret", secret)
	putReq.Header.Set("X-Device-Variant", "wall")
	putReq.Header.Set("X-Firmware-Version", "2.0.0")
	resp, _ = client.Do(putReq)
	resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("device register failed: %d", resp.StatusCode)
	}

	// List devices with admin session cookie — must not leak secretHash
	listReq, _ := http.NewRequest(http.MethodGet, srv.URL+"/admin/api/devices", nil)
	listReq.AddCookie(sessionCookie)
	resp, _ = client.Do(listReq)
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200 listing devices, got %d", resp.StatusCode)
	}
	var rawBuf bytes.Buffer
	_, _ = rawBuf.ReadFrom(resp.Body)
	resp.Body.Close()
	if strings.Contains(rawBuf.String(), "secretHash") {
		t.Fatalf("admin API leaked secretHash: %s", rawBuf.String())
	}

	// Admin updates device config + friendly name
	updReq, _ := http.NewRequest(http.MethodPut, srv.URL+"/admin/api/devices/"+uuid,
		strings.NewReader(`{"name":"Wohnzimmer","config":{"stops":[],"displayMode":"one_line","displayRotation":2,"quietTime":{"startMin":0,"endMin":360,"intervalMin":30},"fineRefreshSec":10}}`))
	updReq.AddCookie(sessionCookie)
	resp, _ = client.Do(updReq)
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200 on admin PUT, got %d", resp.StatusCode)
	}
	resp.Body.Close()

	// Device GET receives the updated config
	devGet, _ := http.NewRequest(http.MethodGet, srv.URL+"/v1/config?device="+uuid, nil)
	devGet.Header.Set("Authorization", "Bearer shared-token")
	devGet.Header.Set("X-Device-Secret", secret)
	resp, _ = client.Do(devGet)
	var cfg RemoteConfig
	_ = json.NewDecoder(resp.Body).Decode(&cfg)
	resp.Body.Close()
	if cfg.DisplayMode != "one_line" || cfg.DisplayRotation != 2 || cfg.QuietTime.IntervalMin != 30 {
		t.Fatalf("device did not see admin update: %+v", cfg)
	}

	// Admin PUT with oversized station list (>4000 bytes JSON) is rejected with 400
	bigStops := make([]StopConfig, 0, 120)
	for i := 0; i < 120; i++ {
		bigStops = append(bigStops, StopConfig{
			StopID: "60201000",
			Directions: []DirectionFilter{
				{LineID: "214433700", DirectionID: "1", RBL: "4101"},
			},
		})
	}
	bigPayload, _ := json.Marshal(adminDeviceUpdate{
		Config: &RemoteConfig{
			Stops:          bigStops,
			DisplayMode:    "one_line",
			FineRefreshSec: 30,
			QuietTime:      QuietTime{StartMin: 60, EndMin: 300, IntervalMin: 15},
		},
	})
	bigReq, _ := http.NewRequest(http.MethodPut, srv.URL+"/admin/api/devices/"+uuid, bytes.NewReader(bigPayload))
	bigReq.AddCookie(sessionCookie)
	resp, _ = client.Do(bigReq)
	resp.Body.Close()
	if resp.StatusCode != http.StatusBadRequest {
		t.Fatalf("expected 400 for oversized stops list, got %d", resp.StatusCode)
	}

	// Admin deletes device
	delReq, _ := http.NewRequest(http.MethodDelete, srv.URL+"/admin/api/devices/"+uuid, nil)
	delReq.AddCookie(sessionCookie)
	resp, _ = client.Do(delReq)
	resp.Body.Close()
	if resp.StatusCode != http.StatusNoContent {
		t.Fatalf("expected 204 on admin DELETE, got %d", resp.StatusCode)
	}

	// Subsequent device GET returns 404
	devGet2, _ := http.NewRequest(http.MethodGet, srv.URL+"/v1/config?device="+uuid, nil)
	devGet2.Header.Set("Authorization", "Bearer shared-token")
	devGet2.Header.Set("X-Device-Secret", secret)
	resp, _ = client.Do(devGet2)
	resp.Body.Close()
	if resp.StatusCode != http.StatusNotFound {
		t.Fatalf("expected 404 after delete, got %d", resp.StatusCode)
	}
}
