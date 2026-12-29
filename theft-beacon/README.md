# theft-beacon

Tiny beacon receiver for the Öffi Display battery variant's stolen mode. The
device, when its home Wi-Fi disappears, scans for open networks and POSTs the
scan results here so you can geo-locate it via the reported BSSIDs.

Single static Go binary, `FROM scratch` image (~8 MB), no dependencies.
Reports are appended to `DATA_DIR/<device-mac>.jsonl`, one JSON object per
line with `received_at` and `remote_addr` added server-side.

## Run

```sh
cat <<'EOF' > .env
BEACON_TOKEN=some-long-random-token
ADMIN_PASSWORD=your-admin-password
EOF
docker compose up -d --build
```

Put a TLS-terminating reverse proxy (Caddy/Traefik/nginx) in front and point
`THEFT_BEACON_URL` / `THEFT_BEACON_TOKEN` in `include/config.h` (or
matching `-D` build flags) at it. The beacon endpoint **must** return `204` on
success — the firmware deliberately counts only 204 as delivered so captive
portals answering `200` can't fake delivery.

## API

| Route | Auth | Description |
|-------|------|-------------|
| `POST /v1/beacon` | `BEACON_TOKEN` | Store a beacon, responds 204 |
| `GET /v1/devices` | `BEACON_TOKEN` | List device MACs that have reported beacons |
| `GET /v1/beacons?device=<mac>` | `BEACON_TOKEN` | Dump stored beacon reports (NDJSON) |
| `GET /v1/config?device=<uuid>` | `BEACON_TOKEN` + `X-Device-Secret` | Fetch stored remote config for a device (404 if unregistered) |
| `PUT /v1/config?device=<uuid>` | `BEACON_TOKEN` + `X-Device-Secret` | Register (TOFU) or update a device's remote config |
| `GET /admin` | Basic Auth (`ADMIN_PASSWORD`) | Web UI to view and configure registered devices |
| `GET /admin/api/devices` | Basic Auth (`ADMIN_PASSWORD`) | List registered devices and configs |
| `GET/PUT/DELETE /admin/api/devices/<uuid>` | Basic Auth (`ADMIN_PASSWORD`) | Inspect, update, or remove a device config |
| `GET /admin/api/stops` | Basic Auth (`ADMIN_PASSWORD`) | Gzipped Vienna stops catalogue for the admin UI |
| `GET /healthz` | none | Liveness |

Device config routes require both `Authorization: Bearer $BEACON_TOKEN` and a
per-device `X-Device-Secret` header generated once in NVS. On first `PUT` for an
unknown UUID, the server stores `SHA-256(X-Device-Secret)` (TOFU) and rejects
future requests for that UUID with any other secret (`403 Forbidden`).

Admin routes use HTTP Basic Auth (username `admin`, password `$ADMIN_PASSWORD`)
and fail closed (`503`) if `ADMIN_PASSWORD` is unset.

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
