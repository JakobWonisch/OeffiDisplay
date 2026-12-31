# Öffi Display

A small desk display that shows live departure times of Vienna's public transport ("Öffis", Wiener Linien) for a few
user-selected stops, lines and directions. It runs C++ firmware (Arduino/PlatformIO) in two hardware variants from
one repo:

- **wall** (`env:esp32dev`): ESP32 + 128×64 SH1106 OLED, wall-powered, always on, admin AP at boot.
- **battery** (`env:xiao-esp32c3`): Seeed XIAO ESP32-C3 + e-ink, deep-sleeps between 30 s wake cycles; setup mode
  is triggered by a reed switch. Includes an anti-theft "stolen mode" that phones home Wi-Fi scans.

The housing is 3D-printed, shaped like a tram stop sign ("Straba" = Straßenbahn).

## How it works

```
Wiener Linien realtime API  <--  ESP32 (C++/PlatformIO, HTTPS)  -->  SH1106 OLED
  ogd_realtime/monitor            polls every 5 s                   2 departures per page
```

1. **Boot / config mode** (`src/admin_server.cpp`): the ESP32 opens an open wifi hotspot "Öffi Display"
   (192.168.0.1) and serves a config page for 90 s (`AP_UPTIME_AFTER_BOOT_MS`). If someone connects, it stays
   open until "Starten" (`/start`) is pressed. Selected stops/directions, wifi credentials and the display mode
   are saved in ESP32 NVS flash (`src/persistence.cpp`).
2. **Run mode**: the device joins the configured wifi (`src/networking.cpp`) and `src/realtime_client.cpp` polls
   the Wiener Linien monitor API every `REALTIME_INTERVAL_MS` milliseconds. The admin UI stays reachable at
   `http://oeffi.local` (mDNS).
3. **Rendering** (`lib/oeffi_core/src/display_state.cpp`): departures are grouped by line + trip and shown either
   two lines per page (default) or one line per page, cycling through the next departures and then the next page.
4. **OTA updates** (`src/ota_updater.cpp`): the firmware polls GitHub Releases for a newer SemVer tag and flashes
   itself from the variant-matching firmware asset (with rollback protection).

## Project structure

| Path | Contents |
| --- | --- |
| `src/` | ESP32 firmware sources shared by both variants (`admin_server`, `networking`, `realtime_client`, `persistence`, `ota_updater`), plus variant-specific code in `src/wall/` and `src/battery/` (`main.cpp`, `display`, `power`, `theft`) |
| `include/` | `config.h` + per-variant `config_wall.h`/`config_battery.h` (all tunables: pins, timeouts, OTA repo, stolen mode), `github_root_cas.h`, generated `generated_assets.h` |
| `homebase/` | Go backend service (scratch Docker image) handling stolen-mode Wi-Fi beacons, hourly battery heartbeats (SQLite + ntfy overdue alerts), remote device config sync, and `/admin` UI |
| `lib/oeffi_core/` | Platform-independent logic: stop query/JSON, Wiener Linien parsing, display paging, SemVer — covered by native unit tests |
| `assets/` | `admin.html`, `startup.html`, `clean-stops.csv` (stop catalogue); embedded into the firmware by `scripts/embed_assets.py` |
| `test/` | Unity tests, run on the host with `pio test -e native` |
| `api-proxy/` | Legacy Flask proxy + Dockerfile (no longer used by the C++ firmware, which calls Wiener Linien directly) |
| `data-cleanup/` | Wiener Linien OGD CSVs and `clean-stops.py`, which generates `clean-stops.csv` |
| `model/` | STL files of the 3D-printed housing (base, mast, display case, top) |
| `http/` | Example request against the Wiener Linien realtime API |

### Stop selection format

Selections travel as `stopId+lineId-directionId-lineId-directionId,...` (e.g. `?stops=4411+301-1-302-2`). This is
parsed by `oeffi::parseStopsQuery` and stored as
`{"stops": [{"stopId": "...", "directions": [{"lineId": "...", "directionId": "..."}]}]}`.

### Regenerating the stop catalogue

Download the current Wiener Linien OGD CSVs into `data-cleanup/`, then:

```
cd data-cleanup
python clean-stops.py
cp clean-stops.csv ../assets/clean-stops.csv
```

Each output row is `stopId;stopName;lineId;lineName;directionId;directionName;...` (one stop per DIVA, with each
line's two end stations as direction names).

## Setup

On startup the Öffi Display exposes a Wi-Fi hotspot and admin web server for 90 seconds (and stays open once a browser connects):

1. Turn on the Öffi Display by plugging it in
2. Connect to the `Öffi Display` Wi-Fi hotspot
3. Navigate to `http://192.168.0.1` in your browser
4. Select stations/lines and Wi-Fi settings, then click **Starten**

Once connected to Wi-Fi, the admin UI remains accessible on your LAN at `http://oeffi.local`.

On the battery variant there is no boot-time portal to save power — close the reed switch (magnet on the GPIO3
contact) to open the setup portal at the next wake, capped at 5 minutes (`SETUP_PORTAL_MAX_MS`).

## Battery variant (XIAO ESP32-C3 + e-ink)

The battery variant trades responsiveness for power: it wakes every `WAKE_INTERVAL_US` (30 s default), fetches
departures over a fast RTC-cached Wi-Fi connect (BSSID + channel remembered across deep sleeps), renders to e-ink,
checks for OTA once a day, and goes back to deep sleep. The reed switch triggers the setup portal and also works
as a wake source from deep sleep.

### Anti-theft: stolen mode (`src/battery/theft.cpp`)

If the configured Wi-Fi is unreachable for `STOLEN_AFTER_MISSES` consecutive wakes (default 2), the device assumes
it was taken and switches to stolen mode:

1. Wake every `STOLEN_WAKE_INTERVAL_US` (default 60 s) and scan all Wi-Fi networks in range.
2. If the home SSID shows up in a scan, reconnect and resume normal operation — stolen mode ends.
3. Otherwise connect to the first open (unencrypted) network, strongest signal first, and POST the scan results
   to `HOMEBASE_URL/v1/beacon`. Only an HTTP `204` response counts as delivered, so captive portals can't fake it.
4. An AP that grants an IP but can't deliver (captive portal, no egress, server down) is BSSID-blacklisted for
   `STOLEN_BLACKLIST_US` (24 h) — the next candidate is tried immediately, and future wakes skip the dead one.
5. On success or when no usable open networks remain, sleep until the next stolen interval.

The reported BSSIDs + RSSI are exactly what Wi-Fi geolocation databases (BeaconDB, WiGLE, Google Geolocation API)
index, and the receiver additionally logs the public IP the beacon arrived from.

### Configure before flashing

Stolen mode, hourly heartbeats, and remote config sync all talk to your `homebase` server. In `include/config.h` (or via
`-D` build flags) set:

```c
#define HOMEBASE_URL   "https://homebase.your-domain.tld"
#define HOMEBASE_TOKEN "same-token-as-HOMEBASE_TOKEN-on-the-server"
```

- Deploy the server first: `homebase/` (`docker compose up -d --build`, set `HOMEBASE_TOKEN` in `.env`, put a
  TLS proxy in front — see `homebase/README.md`). The beacon and heartbeat endpoints **must** answer `204` on success.
- The token is sent as `Authorization: Bearer …`; keep it out of git (e.g. a private `extra_configs` ini).
- For OTA-released firmware, don't hardcode it: the CI release job bakes in `HOMEBASE_URL` (**variable**)
  and `HOMEBASE_TOKEN` (**secret**) from the `Deploy` GitHub environment via `scripts/env_flags.py` — Settings →
  Environments → `Deploy`. Use a quote-/space-free token (hex or base64url). Caveat: the token is inside the released `.bin`, so
  if your releases are public, treat it as extractable — it only keeps casual spam out.
- Optional tuning in `config_battery.h`: `STOLEN_WAKE_INTERVAL_US`, `STOLEN_AFTER_MISSES`, scan/connect/HTTP
  timeouts, `STOLEN_BLACKLIST_US`, `STOLEN_MAX_ATTEMPTS_PER_WAKE`.
- Wi-Fi credentials and stops are **not** compile-time settings — they're entered via the reed-switch setup portal
  after flashing, same as the wall variant.

Then flash with `pio run -e xiao-esp32c3 -t upload`.

## Architecture

- **Direct Wiener Linien HTTPS polling:** Queries `https://www.wienerlinien.at/ogd_realtime/monitor` directly using `ArduinoJson` streaming filters, eliminating the need for the external Flask proxy in `api-proxy/`.
- **Embedded compressed assets:** `scripts/embed_assets.py` bundles `assets/admin.html` (split around its runtime placeholders), `assets/startup.html` (gzipped), and `assets/clean-stops.csv` (converted to `stops.json.gz`, ~62 KB) directly into the firmware binary.
- **Auto-pull OTA updates:** Checks GitHub Releases (`JakobWonisch/OeffiDisplay`) for a newer SemVer tag (wall: 15 s after Wi-Fi connect then every 6 h, or on demand from the admin page; battery: once a day). Each variant downloads its matching asset — `firmware-wall.bin` / `firmware-battery.bin`, plus a `firmware.bin` wall copy kept for pre-split devices — flashes the inactive OTA partition (`partitions.csv`), and reboots with automatic rollback protection.

## Development (PlatformIO)

Install [PlatformIO](https://platformio.org/) (`pip install platformio` or the VS Code extension). On NixOS,
`nix develop` provides PlatformIO plus the Python deps for the api-proxy and data-cleanup tooling.

```bash
# Build firmware (wall / battery / both)
pio run -e esp32dev
pio run -e xiao-esp32c3
pio run

# Flash over USB
pio run -e esp32dev -t upload
pio run -e xiao-esp32c3 -t upload

# Serial monitor
pio device monitor

# Run native unit tests on host
pio test -e native
```

### Publishing an OTA Update

Tag a new SemVer release and push it:

```bash
git tag v1.0.1
git push origin v1.0.1
```

The GitHub Actions workflow (`.github/workflows/firmware.yml`) builds both envs with `-DFIRMWARE_VERSION="1.0.1"` and attaches `firmware-wall.bin`, `firmware-battery.bin` and `firmware.bin` (wall copy for pre-split devices) to the GitHub Release. Deployed displays will automatically pull and install their variant's asset.

## Hardware

**wall** (`env:esp32dev`):

- ESP32 Dev Module (4 MB Flash, 520 KB SRAM)
- 128×64 SH1106 I2C OLED (`SDA=21`, `SCL=22`, 400 kHz)
- 3D-printed enclosure STLs in `model/`

**battery** (`env:xiao-esp32c3`):

- Seeed XIAO ESP32-C3 (4 MB Flash, 400 KB SRAM)
- Waveshare 1.54" 200×200 b/w e-ink (SSD1681, `GxEPD2_154_D67`) on SPI: `SCK=GPIO8`, `MOSI=GPIO10`, `CS=20`, `DC=21`, `RST=5`, `BUSY=4`
- Reed switch to GND on GPIO3 (RTC-capable wake pin; external pull-up recommended)
- Battery + power management of your choice (fuel gauge/ADC monitoring is not implemented yet)
