# theft-beacon

Tiny beacon receiver for the Öffi Display battery variant's stolen mode. The
device, when its home Wi-Fi disappears, scans for open networks and POSTs the
scan results here so you can geo-locate it via the reported BSSIDs.

Single static Go binary, `FROM scratch` image (~8 MB), no dependencies.
Reports are appended to `DATA_DIR/<device-mac>.jsonl`, one JSON object per
line with `received_at` and `remote_addr` added server-side.

## Run

```sh
echo 'BEACON_TOKEN=some-long-random-token' > .env
docker compose up -d --build
```

Put a TLS-terminating reverse proxy (Caddy/Traefik/nginx) in front and point
`THEFT_BEACON_URL` / `THEFT_BEACON_TOKEN` in `include/config_battery.h` (or
matching `-D` build flags) at it. The beacon endpoint **must** return `204` on
success — the firmware deliberately counts only 204 as delivered so captive
portals answering `200` can't fake delivery.

## API

| Route                  | Auth | Description                              |
|------------------------|------|------------------------------------------|
| `POST /v1/beacon`      | yes  | Store a beacon, responds 204             |
| `GET /v1/devices`      | yes  | List device MACs that have reported      |
| `GET /v1/beacons?device=<mac>` | yes | Dump stored reports (NDJSON)     |
| `GET /healthz`         | no   | Liveness                                 |

Auth is `Authorization: Bearer $BEACON_TOKEN` when the env var is set
(recommended; without it the endpoint is world-writable).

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
