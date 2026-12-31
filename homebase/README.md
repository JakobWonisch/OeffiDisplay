# homebase

Backend service for Öffi Display (wall + battery variants):

- **Stolen-mode Wi-Fi beacons** (`POST /v1/beacon`, `GET /v1/beacons`, `GET /v1/devices`): receives Wi-Fi scan reports from a stolen battery display and logs each ping to SQLite (`theft_beacons` table) as a chronological timeline.
- **Hourly battery heartbeats** (`POST /v1/heartbeat`): logs each liveness ping into SQLite (`<DATA_DIR>/heartbeat.db`) and sends an alert to your `ntfy.sh` server if a heartbeat is overdue (`HEARTBEAT_INTERVAL + HEARTBEAT_GRACE`, default `60m + 10m`).
- **Remote device configuration** (`GET`/`PUT /v1/config?device=<uuid>`): syncs stations, display mode/rotation, quiet time, and fine refresh interval for wall and battery displays using TOFU per-device secrets (`X-Device-Secret`).
- **Unified `/admin` UI**: bcrypt password-protected web dashboard showing battery heartbeat status, the last 24 pings, and remote device configuration management.

## Environment variables

| Variable | Default | Description |
| --- | --- | --- |
| `HOMEBASE_TOKEN` | _(required in compose)_ | Shared bearer token required on all `/v1/*` device requests (`Authorization: Bearer <token>`). |
| `ADMIN_PASSWORD_HASH` | _(disabled)_ | Bcrypt hash (raw `$2a$...` or base64-encoded to avoid `$` escaping in `.env`) for `/admin` login. If unset, `/admin` and `/admin/api/*` fail closed with `503`. |
| `SESSION_SECRET` | _(random per boot)_ | HMAC secret for `/admin` session cookies (set a stable random value so logins survive restarts). |
| `NTFY_URL` | _(disabled)_ | Full ntfy topic URL (e.g. `https://ntfy.example.com/oeffi-display`) for overdue heartbeat alerts. |
| `NTFY_USER` | _(empty)_ | Optional ntfy HTTP Basic auth username (used with `NTFY_PASS`). |
| `NTFY_PASS` | _(empty)_ | Optional ntfy HTTP Basic auth password (used with `NTFY_USER`). |
| `NTFY_TOKEN` | _(empty)_ | Optional ntfy Bearer token (takes precedence over Basic auth if set). |
| `HEARTBEAT_INTERVAL` | `60m` | Expected interval between battery heartbeats. |
| `HEARTBEAT_GRACE` | `10m` | Overdue grace period before sending an ntfy alert. |
| `DATA_DIR` | `/data` | Directory for `configs/<uuid>.json` and SQLite `heartbeat.db` (heartbeats + theft beacons). |
| `DB_PATH` | `<DATA_DIR>/heartbeat.db` | Override SQLite database path. |
| `LISTEN_ADDR` | `:8080` | HTTP listen address. |

## Quick start (Docker Compose)

1. Generate a bcrypt password hash for `/admin` (use the `base64:` line in `.env` so Docker Compose does not interpolate `$`):

   ```sh
   docker compose build
   docker compose run --rm homebase -hash-password 'your-admin-password'
   ```

2. Create `.env` in `homebase/`:

   ```env
   HOMEBASE_TOKEN=<long-random-token>
   ADMIN_PASSWORD_HASH=<base64-hash-from-step-1>
   SESSION_SECRET=<long-random-secret>
   NTFY_URL=https://ntfy.example.com/oeffi-display
   NTFY_USER=your-ntfy-user
   NTFY_PASS=your-ntfy-pass
   ```

3. Start the service behind your TLS reverse proxy (Caddy, nginx, Traefik):

   ```sh
   docker compose up -d
   ```

4. Configure firmware builds (or GitHub Actions `Deploy` environment variable + secret):
   - `HOMEBASE_URL=https://homebase.example.com`
   - `HOMEBASE_TOKEN=<same-token>`

## Endpoints

| Method & Path | Auth | Description |
| --- | --- | --- |
| `POST /v1/beacon` | `HOMEBASE_TOKEN` | Store stolen-mode Wi-Fi scan (`204 No Content`). |
| `GET /v1/beacons?device=<mac>` | `HOMEBASE_TOKEN` | Dump stored beacon JSONL for a device. |
| `GET /v1/devices` | `HOMEBASE_TOKEN` | List MACs with stored beacons. |
| `POST /v1/heartbeat` | `HOMEBASE_TOKEN` | Record a battery liveness ping (`204 No Content`). |
| `GET`/`PUT /v1/config?device=<uuid>` | `HOMEBASE_TOKEN` + `X-Device-Secret` | Fetch or update remote device config (TOFU on first `PUT`). |
| `GET /admin` | Session cookie | Login page or unified Homebase admin UI (heartbeats + remote config). |
| `POST /admin/login`, `POST /admin/logout` | — | Session cookie login/logout. |
| `GET /admin/api/heartbeats` | Session cookie | Heartbeat status and last 24 pings JSON. |
| `GET /admin/api/stops` | Session cookie | Embedded gzipped Wiener Linien stop catalogue. |
| `GET /admin/api/devices`, `GET`/`PUT`/`DELETE /admin/api/devices/<uuid>` | Session cookie | Remote device config CRUD. |
| `GET /healthz` | None | Health check (`200 OK`). |
