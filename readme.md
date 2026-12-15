# Öffi Display

A small desk display that shows live departure times of Vienna's public transport ("Öffis", Wiener Linien) for a few
user-selected stops, lines and directions. It runs C++ firmware (Arduino/PlatformIO) on an ESP32 driving a 128x64
SH1106 OLED and sits in a 3D-printed housing shaped like a tram stop sign ("Straba" = Straßenbahn).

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
   itself from a `firmware.bin` asset (with rollback protection).

## Project structure

| Path | Contents |
| --- | --- |
| `src/` | ESP32 firmware sources (`main.cpp`, `admin_server`, `networking`, `realtime_client`, `persistence`, `display`, `ota_updater`) |
| `include/` | `config.h` (all tunables: pins, timeouts, OTA repo), `github_root_cas.h`, generated `generated_assets.h` |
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

## Architecture

- **Direct Wiener Linien HTTPS polling:** Queries `https://www.wienerlinien.at/ogd_realtime/monitor` directly using `ArduinoJson` streaming filters, eliminating the need for the external Flask proxy in `api-proxy/`.
- **Embedded compressed assets:** `scripts/embed_assets.py` bundles `assets/admin.html` (split around its runtime placeholders), `assets/startup.html` (gzipped), and `assets/clean-stops.csv` (converted to `stops.json.gz`, ~62 KB) directly into the firmware binary.
- **Auto-pull OTA updates:** Checks GitHub Releases (`JakobWonisch/OeffiDisplay`) 15 seconds after connecting to Wi-Fi and every 6 hours thereafter (or on demand from the admin page). If a newer SemVer release tag (`vX.Y.Z`) contains a `firmware.bin` asset, it downloads, flashes to the inactive OTA partition (`partitions.csv`), and reboots with automatic rollback protection.

## Development (PlatformIO)

Install [PlatformIO](https://platformio.org/) (`pip install platformio` or the VS Code extension). On NixOS,
`nix develop` provides PlatformIO plus the Python deps for the api-proxy and data-cleanup tooling.

```bash
# Build ESP32 firmware
pio run -e esp32dev

# Flash over USB
pio run -e esp32dev -t upload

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

The GitHub Actions workflow (`.github/workflows/firmware.yml`) builds `firmware.bin` with `-DFIRMWARE_VERSION="1.0.1"` and attaches it to the GitHub Release. Deployed displays will automatically pull and install it.

## Hardware

- ESP32 Dev Module (4 MB Flash, 520 KB SRAM)
- 128×64 SH1106 I2C OLED (`SDA=21`, `SCL=22`, 400 kHz)
- 3D-printed enclosure STLs in `model/`
