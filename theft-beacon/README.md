# theft-beacon

Lightweight Go backend for the Öffi Display battery variant:

1. **Stolen-mode beacons**: when home Wi-Fi disappears, the display scans open
   networks and POSTs BSSID/RSSI reports to `POST /v1/beacon`, stored in
   `DATA_DIR/<device-mac>.jsonl`.
2. **Hourly heartbeats**: during normal operation, the display pings
   `POST /v1/heartbeat` once per hour. Pings are logged to SQLite
   (`DATA_DIR/heartbeat.db`), viewable on `/admin` (last ping + last 24 pings),
   and trigger an `ntfy.sh` notification if a heartbeat is more than 10 minutes
   overdue.

Single static Go binary (`CGO_ENABLED=0`), `FROM scratch` image with CA certs.

## Run

Generate a bcrypt hash for the `/admin` password:

```sh
docker compose build
# Option A: raw bcrypt (escape each $ as $$ in .env for Docker Compose)
docker compose run --rm theft-beacon -hash-password 'your-password'
# Option B: base64-encoded bcrypt (no $ escaping needed in .env)
docker compose run --rm theft-beacon -hash-password 'your-password' | base64 -w0
```

Create `.env`:

```sh
HOMEBASE_TOKEN=some-long-random-token
ADMIN_PASSWORD_HASH=<bcrypt-or-base64-bcrypt-hash>
SESSION_SECRET=some-other-random-secret
NTFY_URL=https://ntfy.example.com/oeffi-display
# Optional ntfy auth (username+password or bearer token):
NTFY_USER=your-ntfy-user
NTFY_PASS=your-ntfy-password
# NTFY_TOKEN=tk_...
# HEARTBEAT_INTERVAL=60m
# HEARTBEAT_GRACE=10m
```

Start the service:

```sh
docker compose up -d --build
```

Put a TLS-terminating reverse proxy (Caddy/Traefik/nginx) in front and point
`HOMEBASE_URL` / `HOMEBASE_TOKEN` in `include/config_battery.h` (or matching
`-D` build flags / GitHub Actions vars & secrets) at it (e.g.
`https://homebase.example.com`). The firmware derives `/v1/beacon` and
`/v1/heartbeat` from `HOMEBASE_URL` (legacy `THEFT_BEACON_URL` /
`THEFT_BEACON_TOKEN` / `BEACON_TOKEN` names continue to work as fallbacks).
Both endpoints return `204` on success.

## API

| Route                           | Auth          | Description                                      |
|---------------------------------|---------------|--------------------------------------------------|
| `POST /v1/beacon`               | Bearer token  | Store a stolen-mode beacon, responds 204         |
| `GET /v1/devices`               | Bearer token  | List device MACs that have reported beacons      |
| `GET /v1/beacons?device=<mac>`  | Bearer token  | Dump stored beacon reports (NDJSON)              |
| `POST /v1/heartbeat`            | Bearer token  | Log a heartbeat in SQLite, responds 204          |
| `GET /admin`                    | Password cookie | Login page / dashboard (last ping + last 24)   |
| `GET /healthz`                  | none          | Liveness                                         |

Auth for `/v1/*` is `Authorization: Bearer $BEACON_TOKEN` when the env var is
set (recommended; without it the endpoints are world-writable).

```sh
curl -H "Authorization: Bearer $BEACON_TOKEN" \
  'https://beacon.example.com/v1/beacons?device=aa:bb:cc:dd:ee:ff'
```

## Locating the device from a report

Each report's `wifis` array has `{bssid, ssid, rssi, ch}` — exactly what Wi-Fi
geolocation databases index:

- **BeaconDB** (beacondb.net) — community MLS replacement, free API.
- **WiGLE** (wigle.net) — huge wardriving DB, free account + API.
- **Google Geolocation API** — paid, takes `wifiAccessPoints` with
  `macAddress`/`signalStrength`/`channel` (maps 1:1 onto the beacon fields).
- **`remote_addr`** — the public IP of the open network the device phoned home
  through. Coarse, but often pins the venue (ISP geolocation) on its own.

`rssi` lets the lookup weight nearby APs higher; repeated beacons over time
reveal whether the device is stationary or moving.
