package main

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"html/template"
	"net/http"
	"strconv"
	"strings"
	"time"

	"golang.org/x/crypto/bcrypt"
)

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

	pings, err := s.store.Recent(adminPingLimit)
	if err != nil {
		http.Error(w, "database error", http.StatusInternalServerError)
		return
	}

	now := s.now()
	threshold := s.ntfyCfg.OverdueThreshold()

	type pingRow struct {
		Index     int
		TimeISO   string
		TimeUTC   string
		Age       string
		Gap       string
		Device    string
		RemoteIP  string
	}

	data := struct {
		StatusClass   string
		StatusLabel   string
		StatusDetail  string
		HasLastPing   bool
		LastPingISO   string
		LastPingUTC   string
		LastPingAge   string
		IntervalLabel string
		GraceLabel    string
		NtfyEnabled   bool
		Pings         []pingRow
	}{
		StatusClass:   "muted",
		StatusLabel:   "No pings yet",
		StatusDetail:  "Waiting for the first heartbeat from the display.",
		IntervalLabel: formatDurationShort(s.ntfyCfg.Interval),
		GraceLabel:    formatDurationShort(s.ntfyCfg.Grace),
		NtfyEnabled:   s.ntfyCfg.URL != "",
	}

	if len(pings) > 0 {
		latest := pings[0]
		age := now.Sub(latest.ReceivedAt)
		data.HasLastPing = true
		data.LastPingISO = latest.ReceivedAt.UTC().Format(time.RFC3339)
		data.LastPingUTC = latest.ReceivedAt.UTC().Format("2006-01-02 15:04:05 UTC")
		data.LastPingAge = formatDurationShort(age) + " ago"
		if age > threshold {
			overdueBy := age - s.ntfyCfg.Interval
			data.StatusClass = "overdue"
			data.StatusLabel = "Overdue"
			data.StatusDetail = fmt.Sprintf("Last heartbeat was %s ago (%s overdue).",
				formatDurationShort(age), formatDurationShort(overdueBy))
		} else {
			data.StatusClass = "ok"
			data.StatusLabel = "Online"
			data.StatusDetail = fmt.Sprintf("Last heartbeat received %s ago.", formatDurationShort(age))
		}
	}

	for i, p := range pings {
		gap := "—"
		if i+1 < len(pings) {
			gap = formatDurationShort(p.ReceivedAt.Sub(pings[i+1].ReceivedAt))
		}
		data.Pings = append(data.Pings, pingRow{
			Index:    i + 1,
			TimeISO:  p.ReceivedAt.UTC().Format(time.RFC3339),
			TimeUTC:  p.ReceivedAt.UTC().Format("2006-01-02 15:04:05 UTC"),
			Age:      formatDurationShort(now.Sub(p.ReceivedAt)) + " ago",
			Gap:      gap,
			Device:   p.Device,
			RemoteIP: p.RemoteAddr,
		})
	}

	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	_ = adminDashboardTmpl.Execute(w, data)
}

func (s *server) handleAdminLogin(w http.ResponseWriter, r *http.Request) {
	if len(s.adminPassHash) == 0 {
		http.Error(w, "admin disabled: set ADMIN_PASSWORD_HASH", http.StatusServiceUnavailable)
		return
	}
	if r.Method == http.MethodGet {
		http.Redirect(w, r, "/admin", http.StatusSeeOther)
		return
	}
	if r.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if err := r.ParseForm(); err != nil {
		s.renderLogin(w, http.StatusBadRequest, "Invalid form submission.")
		return
	}
	if s.loginSem != nil {
		select {
		case s.loginSem <- struct{}{}:
			defer func() { <-s.loginSem }()
		default:
			http.Error(w, "too many login attempts", http.StatusTooManyRequests)
			return
		}
	}
	password := r.FormValue("password")
	if err := bcrypt.CompareHashAndPassword(s.adminPassHash, []byte(password)); err != nil {
		if s.loginFailDelay > 0 {
			time.Sleep(s.loginFailDelay)
		}
		s.renderLogin(w, http.StatusUnauthorized, "Invalid password.")
		return
	}

	expires := s.now().Add(sessionDuration)
	http.SetCookie(w, &http.Cookie{
		Name:     sessionCookieName,
		Value:    signSession(s.sessionSecret, expires),
		Path:     "/admin",
		Expires:  expires,
		MaxAge:   int(sessionDuration.Seconds()),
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

func (s *server) renderLogin(w http.ResponseWriter, status int, errMsg string) {
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = adminLoginTmpl.Execute(w, struct{ Error string }{Error: errMsg})
}

var adminLoginTmpl = template.Must(template.New("login").Parse(`<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Öffi Display Admin — Login</title>
<style>
  :root { color-scheme: light dark; }
  body { font-family: system-ui, -apple-system, sans-serif; margin: 0; min-height: 100vh; display: grid; place-items: center; background: Canvas; color: CanvasText; }
  .card { width: min(360px, 90vw); padding: 1.5rem; border: 1px solid color-mix(in srgb, CanvasText 18%, transparent); border-radius: 10px; }
  h1 { margin: 0 0 1rem; font-size: 1.25rem; }
  label { display: block; font-size: 0.9rem; margin-bottom: 0.4rem; }
  input[type=password] { width: 100%; box-sizing: border-box; padding: 0.6rem 0.7rem; font-size: 1rem; border-radius: 6px; border: 1px solid color-mix(in srgb, CanvasText 25%, transparent); background: Field; color: FieldText; }
  button { margin-top: 1rem; width: 100%; padding: 0.65rem; font-size: 1rem; border: 0; border-radius: 6px; background: #1d4ed8; color: #fff; cursor: pointer; }
  button:hover { background: #1e40af; }
  .err { margin: 0 0 1rem; padding: 0.6rem 0.75rem; border-radius: 6px; background: color-mix(in srgb, #dc2626 15%, transparent); color: #dc2626; font-size: 0.9rem; }
</style>
</head>
<body>
  <form class="card" method="post" action="/admin/login">
    <h1>Öffi Display Admin</h1>
    {{if .Error}}<p class="err">{{.Error}}</p>{{end}}
    <label for="password">Password</label>
    <input id="password" name="password" type="password" autocomplete="current-password" required autofocus>
    <button type="submit">Sign in</button>
  </form>
</body>
</html>
`))

var adminDashboardTmpl = template.Must(template.New("dashboard").Parse(`<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Öffi Display — Heartbeat Admin</title>
<style>
  :root { color-scheme: light dark; }
  body { font-family: system-ui, -apple-system, sans-serif; margin: 0 auto; max-width: 820px; padding: 1.25rem; background: Canvas; color: CanvasText; }
  header { display: flex; flex-wrap: wrap; gap: 0.75rem; align-items: center; justify-content: space-between; margin-bottom: 1.25rem; }
  h1 { margin: 0; font-size: 1.35rem; }
  .actions { display: flex; gap: 0.5rem; }
  .btn { padding: 0.45rem 0.85rem; border-radius: 6px; border: 1px solid color-mix(in srgb, CanvasText 22%, transparent); background: transparent; color: inherit; font-size: 0.9rem; cursor: pointer; text-decoration: none; }
  .summary { display: grid; gap: 0.75rem; grid-template-columns: repeat(auto-fit, minmax(220px, 1fr)); margin-bottom: 1.5rem; }
  .card { padding: 1rem 1.1rem; border: 1px solid color-mix(in srgb, CanvasText 16%, transparent); border-radius: 10px; }
  .label { font-size: 0.8rem; opacity: 0.7; text-transform: uppercase; letter-spacing: 0.04em; margin-bottom: 0.35rem; }
  .value { font-size: 1.25rem; font-weight: 600; }
  .sub { font-size: 0.85rem; opacity: 0.75; margin-top: 0.3rem; }
  .badge { display: inline-block; padding: 0.2rem 0.55rem; border-radius: 999px; font-size: 0.85rem; font-weight: 600; }
  .badge.ok { background: color-mix(in srgb, #16a34a 18%, transparent); color: #15803d; }
  .badge.overdue { background: color-mix(in srgb, #dc2626 18%, transparent); color: #dc2626; }
  .badge.muted { background: color-mix(in srgb, CanvasText 12%, transparent); }
  @media (prefers-color-scheme: dark) {
    .badge.ok { color: #4ade80; }
    .badge.overdue { color: #f87171; }
  }
  h2 { font-size: 1.05rem; margin: 0 0 0.65rem; }
  .table-wrap { overflow-x: auto; border: 1px solid color-mix(in srgb, CanvasText 16%, transparent); border-radius: 10px; }
  table { width: 100%; border-collapse: collapse; font-size: 0.9rem; }
  th, td { text-align: left; padding: 0.6rem 0.8rem; border-bottom: 1px solid color-mix(in srgb, CanvasText 10%, transparent); white-space: nowrap; }
  tr:last-child td { border-bottom: 0; }
  th { font-size: 0.78rem; text-transform: uppercase; letter-spacing: 0.04em; opacity: 0.7; }
  .mono { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 0.85rem; }
  .empty { padding: 1.25rem; text-align: center; opacity: 0.7; }
</style>
</head>
<body>
  <header>
    <h1>Öffi Display — Heartbeats</h1>
    <div class="actions">
      <a class="btn" href="/admin">Refresh</a>
      <form method="post" action="/admin/logout" style="margin:0"><button class="btn" type="submit">Log out</button></form>
    </div>
  </header>

  <section class="summary">
    <div class="card">
      <div class="label">Status</div>
      <div class="value"><span class="badge {{.StatusClass}}">{{.StatusLabel}}</span></div>
      <div class="sub">{{.StatusDetail}}</div>
    </div>
    <div class="card">
      <div class="label">Last Ping</div>
      {{if .HasLastPing}}
        <div class="value" data-iso="{{.LastPingISO}}" title="{{.LastPingUTC}}">{{.LastPingUTC}}</div>
        <div class="sub">{{.LastPingAge}}</div>
      {{else}}
        <div class="value">—</div>
        <div class="sub">No heartbeat recorded yet</div>
      {{end}}
    </div>
    <div class="card">
      <div class="label">Alert Threshold</div>
      <div class="value">{{.IntervalLabel}} + {{.GraceLabel}} grace</div>
      <div class="sub">ntfy alerts: {{if .NtfyEnabled}}enabled{{else}}disabled (NTFY_URL unset){{end}}</div>
    </div>
  </section>

  <h2>Last 24 Pings</h2>
  <div class="table-wrap">
    {{if .Pings}}
    <table>
      <thead>
        <tr>
          <th>#</th>
          <th>Time</th>
          <th>Age</th>
          <th>Interval</th>
          <th>Device</th>
          <th>IP</th>
        </tr>
      </thead>
      <tbody>
        {{range .Pings}}
        <tr>
          <td>{{.Index}}</td>
          <td class="mono" data-iso="{{.TimeISO}}" title="{{.TimeUTC}}">{{.TimeUTC}}</td>
          <td>{{.Age}}</td>
          <td>{{.Gap}}</td>
          <td class="mono">{{if .Device}}{{.Device}}{{else}}—{{end}}</td>
          <td class="mono">{{if .RemoteIP}}{{.RemoteIP}}{{else}}—{{end}}</td>
        </tr>
        {{end}}
      </tbody>
    </table>
    {{else}}
    <div class="empty">No heartbeats recorded yet.</div>
    {{end}}
  </div>

  <script>
    document.querySelectorAll('[data-iso]').forEach(function(el) {
      var d = new Date(el.getAttribute('data-iso'));
      if (!isNaN(d.getTime())) {
        el.textContent = d.toLocaleString(undefined, {
          year: 'numeric', month: '2-digit', day: '2-digit',
          hour: '2-digit', minute: '2-digit', second: '2-digit'
        });
      }
    });
  </script>
</body>
</html>
`))
