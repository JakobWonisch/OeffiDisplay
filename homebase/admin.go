package main

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	_ "embed"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"html/template"
	"io"
	"log"
	"net/http"
	"strconv"
	"strings"
	"time"

	"golang.org/x/crypto/bcrypt"
)

//go:embed admin.html
var adminHTML []byte

const (
	sessionCookieName = "oeffi_admin_session"
	sessionDuration   = 7 * 24 * time.Hour
	adminPingLimit    = 24
)

// parsePasswordHash accepts either a raw bcrypt hash ($2a$/$2b$/$2y$...) or a
// base64-encoded bcrypt hash (handy in Docker Compose .env files where '$' is
// interpolated). Empty input disables the admin UI.
func parsePasswordHash(raw string) ([]byte, error) {
	s := strings.TrimSpace(raw)
	if s == "" {
		return nil, nil
	}
	if isBcryptHash(s) {
		return []byte(s), nil
	}
	for _, enc := range []*base64.Encoding{base64.StdEncoding, base64.RawStdEncoding} {
		if decoded, err := enc.DecodeString(s); err == nil {
			ds := strings.TrimSpace(string(decoded))
			if isBcryptHash(ds) {
				return []byte(ds), nil
			}
		}
	}
	return nil, errors.New("ADMIN_PASSWORD_HASH must be a bcrypt hash ($2a$/$2b$/$2y$) or base64-encoded bcrypt hash")
}

func isBcryptHash(s string) bool {
	return len(s) >= 59 && (strings.HasPrefix(s, "$2a$") || strings.HasPrefix(s, "$2b$") || strings.HasPrefix(s, "$2y$"))
}

func initSessionSecret(envSecret string, passHash []byte) []byte {
	var base []byte
	if envSecret != "" {
		sum := sha256.Sum256([]byte(envSecret))
		base = sum[:]
	} else {
		base = make([]byte, 32)
		if _, err := rand.Read(base); err != nil {
			panic(fmt.Sprintf("crypto/rand failed: %v", err))
		}
	}
	// Mix the current password hash into the signing key so rotating
	// ADMIN_PASSWORD_HASH immediately invalidates existing session cookies.
	mac := hmac.New(sha256.New, base)
	mac.Write(passHash)
	return mac.Sum(nil)
}

func signSession(secret []byte, expiresAt time.Time) string {
	expHex := strconv.FormatInt(expiresAt.UTC().Unix(), 16)
	mac := hmac.New(sha256.New, secret)
	mac.Write([]byte(expHex))
	return expHex + "." + hex.EncodeToString(mac.Sum(nil))
}

func verifySession(secret []byte, token string, now time.Time) bool {
	parts := strings.SplitN(token, ".", 2)
	if len(parts) != 2 {
		return false
	}
	expUnix, err := strconv.ParseInt(parts[0], 16, 64)
	if err != nil {
		return false
	}
	if now.UTC().Unix() >= expUnix {
		return false
	}
	sig, err := hex.DecodeString(parts[1])
	if err != nil {
		return false
	}
	mac := hmac.New(sha256.New, secret)
	mac.Write([]byte(parts[0]))
	return hmac.Equal(sig, mac.Sum(nil))
}

func isHTTPS(r *http.Request) bool {
	return r.TLS != nil || strings.EqualFold(r.Header.Get("X-Forwarded-Proto"), "https")
}

func (s *server) isAdminAuthenticated(r *http.Request) bool {
	if len(s.adminPassHash) == 0 {
		return false
	}
	c, err := r.Cookie(sessionCookieName)
	if err != nil {
		return false
	}
	return verifySession(s.sessionSecret, c.Value, s.now())
}

// requireAdminAPI gates /admin/api/* routes. Fails closed (503) when
// ADMIN_PASSWORD_HASH is unset, and returns 401 when the session cookie is
// missing or invalid. HOMEBASE_TOKEN never grants admin access.
func (s *server) requireAdminAPI(w http.ResponseWriter, r *http.Request) bool {
	if len(s.adminPassHash) == 0 {
		http.Error(w, "admin disabled: set ADMIN_PASSWORD_HASH", http.StatusServiceUnavailable)
		return false
	}
	if !s.isAdminAuthenticated(r) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return false
	}
	return true
}

func (s *server) handleAdmin(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodGet {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if len(s.adminPassHash) == 0 {
		http.Error(w, "admin disabled: set ADMIN_PASSWORD_HASH", http.StatusServiceUnavailable)
		return
	}
	if !s.isAdminAuthenticated(r) {
		s.renderLogin(w, http.StatusOK, "")
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_, _ = w.Write(adminHTML)
}

func (s *server) handleAdminLogin(w http.ResponseWriter, r *http.Request) {
	if len(s.adminPassHash) == 0 {
		http.Error(w, "admin disabled: set ADMIN_PASSWORD_HASH", http.StatusServiceUnavailable)
		return
	}
	if r.Method == http.MethodGet {
		if s.isAdminAuthenticated(r) {
			http.Redirect(w, r, "/admin", http.StatusSeeOther)
			return
		}
		s.renderLogin(w, http.StatusOK, "")
		return
	}
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if err := r.ParseForm(); err != nil {
		http.Error(w, "bad form", http.StatusBadRequest)
		return
	}
	password := r.FormValue("password")

	if s.loginSem != nil {
		select {
		case s.loginSem <- struct{}{}:
			defer func() { <-s.loginSem }()
		default:
			w.Header().Set("Retry-After", "2")
			http.Error(w, "too many login attempts, try again shortly", http.StatusTooManyRequests)
			return
		}
	}

	if err := bcrypt.CompareHashAndPassword(s.adminPassHash, []byte(password)); err != nil {
		time.Sleep(300 * time.Millisecond)
		s.renderLogin(w, http.StatusUnauthorized, "Invalid password.")
		return
	}

	expires := s.now().Add(sessionDuration)
	http.SetCookie(w, &http.Cookie{
		Name:     sessionCookieName,
		Value:    signSession(s.sessionSecret, expires),
		Path:     "/admin",
		Expires:  expires,
		HttpOnly: true,
		Secure:   isHTTPS(r),
		SameSite: http.SameSiteLaxMode,
	})
	http.Redirect(w, r, "/admin", http.StatusSeeOther)
}

func (s *server) handleAdminLogout(w http.ResponseWriter, r *http.Request) {
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	http.SetCookie(w, &http.Cookie{
		Name:     sessionCookieName,
		Value:    "",
		Path:     "/admin",
		MaxAge:   -1,
		HttpOnly: true,
		Secure:   isHTTPS(r),
		SameSite: http.SameSiteLaxMode,
	})
	http.Redirect(w, r, "/admin", http.StatusSeeOther)
}

type heartbeatPingView struct {
	ID         int64  `json:"id"`
	ReceivedAt string `json:"receivedAt"`
	AgeSec     int64  `json:"ageSec"`
	Age        string `json:"age"`
	Device     string `json:"device"`
	RemoteAddr string `json:"remoteAddr"`
}

type heartbeatsResponse struct {
	Status       string              `json:"status"` // "online", "overdue", "never"
	LastPing     *heartbeatPingView  `json:"lastPing,omitempty"`
	ThresholdSec int64               `json:"thresholdSec"`
	IntervalSec  int64               `json:"intervalSec"`
	GraceSec     int64               `json:"graceSec"`
	NtfyEnabled  bool                `json:"ntfyEnabled"`
	Pings        []heartbeatPingView `json:"pings"`
}

func (s *server) handleAdminHeartbeats(w http.ResponseWriter, r *http.Request) {
	if !s.requireAdminAPI(w, r) {
		return
	}
	if r.Method != http.MethodGet {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}

	pings, err := s.store.Recent(adminPingLimit)
	if err != nil {
		http.Error(w, "database error", http.StatusInternalServerError)
		return
	}

	now := s.now().UTC()
	threshold := s.ntfyCfg.OverdueThreshold()

	resp := heartbeatsResponse{
		Status:       "never",
		ThresholdSec: int64(threshold.Seconds()),
		IntervalSec:  int64(s.ntfyCfg.Interval.Seconds()),
		GraceSec:     int64(s.ntfyCfg.Grace.Seconds()),
		NtfyEnabled:  s.ntfyCfg.URL != "",
		Pings:        make([]heartbeatPingView, 0, len(pings)),
	}

	for _, p := range pings {
		age := now.Sub(p.ReceivedAt)
		if age < 0 {
			age = 0
		}
		resp.Pings = append(resp.Pings, heartbeatPingView{
			ID:         p.ID,
			ReceivedAt: p.ReceivedAt.UTC().Format(time.RFC3339),
			AgeSec:     int64(age.Seconds()),
			Age:        formatAge(age),
			Device:     p.Device,
			RemoteAddr: p.RemoteAddr,
		})
	}

	if len(resp.Pings) > 0 {
		last := resp.Pings[0]
		resp.LastPing = &last
		if now.Sub(pings[0].ReceivedAt) > threshold {
			resp.Status = "overdue"
		} else {
			resp.Status = "online"
		}
	}

	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Cache-Control", "no-store")
	_ = json.NewEncoder(w).Encode(resp)
}

func writeJSONError(w http.ResponseWriter, status int, msg string) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(struct {
		Error string `json:"error"`
	}{Error: msg})
}

func (s *server) handleAdminNtfyTest(w http.ResponseWriter, r *http.Request) {
	if !s.requireAdminAPI(w, r) {
		return
	}
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if s.ntfyCfg.URL == "" {
		writeJSONError(w, http.StatusBadRequest, "NTFY_URL ist nicht konfiguriert")
		return
	}

	var req struct {
		Type string `json:"type"`
	}
	if r.Body != nil {
		dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 4096))
		if err := dec.Decode(&req); err != nil && !errors.Is(err, io.EOF) {
			writeJSONError(w, http.StatusBadRequest, "ungültiges JSON")
			return
		}
	}

	kind, title, body, priority, tags, ok := buildTestNtfyNotification(req.Type, s.now().UTC())
	if !ok {
		writeJSONError(w, http.StatusBadRequest, "unbekannter Benachrichtigungstyp")
		return
	}

	if err := sendNtfyMessage(r.Context(), s.ntfyCfg, title, body, priority, tags); err != nil {
		log.Printf("admin ntfy test (%s) failed: %v", kind, err)
		writeJSONError(w, http.StatusBadGateway, err.Error())
		return
	}

	log.Printf("sent admin test ntfy notification (%s) to %s", kind, s.ntfyCfg.URL)
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Cache-Control", "no-store")
	_ = json.NewEncoder(w).Encode(struct {
		OK    bool   `json:"ok"`
		Type  string `json:"type"`
		Title string `json:"title"`
	}{
		OK:    true,
		Type:  kind,
		Title: title,
	})
}

func formatAge(d time.Duration) string {
	if d < time.Minute {
		return fmt.Sprintf("%ds", int(d.Seconds()))
	}
	if d < time.Hour {
		return fmt.Sprintf("%dm", int(d.Minutes()))
	}
	if d < 24*time.Hour {
		h := int(d.Hours())
		m := int(d.Minutes()) % 60
		return fmt.Sprintf("%dh %dm", h, m)
	}
	days := int(d.Hours()) / 24
	h := int(d.Hours()) % 24
	return fmt.Sprintf("%dd %dh", days, h)
}

func (s *server) renderLogin(w http.ResponseWriter, status int, errMsg string) {
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = loginTmpl.Execute(w, struct{ Error string }{Error: errMsg})
}

var loginTmpl = template.Must(template.New("login").Parse(`<!doctype html>
<html lang="de">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Öffi Display – Homebase Login</title>
  <style>
    :root { --primary: #ca0303; --dark: #1d1d1d; }
    * { box-sizing: border-box; }
    html {
      font-family: Cantarell, Arial, sans-serif;
      background-color: #ffffff;
      --color-a: #eee;
      --color-b: #ddd;
      background-image:
        linear-gradient(30deg, var(--color-a) 12%, transparent 12.5%, transparent 87%, var(--color-a) 87.5%, var(--color-a)),
        linear-gradient(150deg, var(--color-a) 12%, transparent 12.5%, transparent 87%, var(--color-a) 87.5%, var(--color-a)),
        linear-gradient(30deg, var(--color-a) 12%, transparent 12.5%, transparent 87%, var(--color-a) 87.5%, var(--color-a)),
        linear-gradient(150deg, var(--color-a) 12%, transparent 12.5%, transparent 87%, var(--color-a) 87.5%, var(--color-a)),
        linear-gradient(60deg, var(--color-b) 25%, transparent 25.5%, transparent 75%, var(--color-b) 75%, var(--color-b)),
        linear-gradient(60deg, var(--color-b) 25%, transparent 25.5%, transparent 75%, var(--color-b) 75%, var(--color-b));
      background-size: 20px 35px;
      background-position: 0 0, 0 0, 10px 18px, 10px 18px, 0 0, 10px 18px;
    }
    body { margin: 0; min-height: 100vh; display: grid; place-items: center; padding: 1rem; color: var(--dark); }
    .card { width: 100%; max-width: 360px; background: #fff; padding: 1.75rem 1.5rem; border: 2px solid var(--dark); }
    h1 { margin: 0 0 1.25rem; font-size: 1.4rem; }
    label { display: block; font-size: 0.9rem; margin-bottom: 0.35rem; font-weight: bold; }
    input[type=password] { width: 100%; height: 2.3rem; padding: 0 0.5rem; border: 2px solid #ccc; font-size: 1rem; }
    button { width: 100%; margin-top: 1rem; padding: 0.6rem 1rem; border: 2px solid var(--primary); background: transparent; color: var(--primary); font-weight: bold; font-size: 1rem; cursor: pointer; }
    button:hover { background: var(--primary); color: #fff; }
    .err { color: var(--primary); font-weight: bold; font-size: 0.9rem; margin: 0 0 0.75rem; }
  </style>
</head>
<body>
  <form class="card" method="post" action="/admin/login">
    <h1>Öffi Display – Homebase</h1>
    {{if .Error}}<p class="err">{{.Error}}</p>{{end}}
    <label for="password">Passwort</label>
    <input id="password" name="password" type="password" autocomplete="current-password" autofocus required>
    <button type="submit">Anmelden</button>
  </form>
</body>
</html>
`))
