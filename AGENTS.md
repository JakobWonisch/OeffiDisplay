# AGENTS.md

Guide for AI agents working on Öffi Display. See `readme.md` for the user-facing overview.

## What this is

ESP32 + SH1106 OLED desk display showing live Wiener Linien departures for selected stops. The firmware is C++
(Arduino framework) built with PlatformIO. `api-proxy/` is a legacy Flask service kept for reference — the C++
firmware calls the Wiener Linien realtime API directly over HTTPS. `data-cleanup/` is an offline CPython script
turning Wiener Linien OGD CSVs into `assets/clean-stops.csv`. `model/` holds STL files for the 3D-printed housing;
`http/` holds a sample API request.

## Firmware flow (`src/`)

`main.cpp` -> `setup()` / `loop()` state machine: `AP_SETUP` -> `WIFI_CONNECTING` -> `RUNNING`

- `src/admin_server.cpp`: open AP "Öffi Display" at 192.168.0.1, `WebServer` on port 80; also reachable at
  `http://oeffi.local` (mDNS) once on wifi. Routes: `/` (GET+POST, admin page; applies `?stops=`,
  `?displayMode=`, `wifiName=`/`wifiPassword=` args), `/stops` (gzipped stop catalogue JSON), `/start`,
  `/ota/status`, `/ota/check` (POST). Closes after `AP_UPTIME_AFTER_BOOT_MS` unless a client connected.
- `src/networking.cpp`: AP on/off, STA connect, mDNS.
- `src/realtime_client.cpp`: polls `https://www.wienerlinien.at/ogd_realtime/monitor` directly every
  `REALTIME_INTERVAL_MS` via `WiFiClientSecure` + `HTTPClient`, streaming the response through an ArduinoJson
  filter (`client.setInsecure()` — no CA pinning for polling).
- `lib/oeffi_core/`: platform-independent logic — `display_state.cpp` (paging: two-lines and one-line display
  modes), `wiener_linien_parser.cpp` (DIVA matching + departure extraction), `stop_parser.cpp` (stop query/JSON),
  `semver.cpp` (OTA version compare). Unit-tested on the host (`test/test_core`, `pio test -e native`).
- `src/display.cpp`: `Display` wraps `U8G2_SH1106_128X64_NONAME_F_HW_I2C` (SDA 21 / SCL 22, `DISPLAY_ROTATION`
  in `config.h`), renders `DisplayFrame`s produced by `DisplayState`.
- `src/persistence.cpp`: `Preferences`/NVS keys `stops`, `wifi_ssid`/`wifi_pass`, `disp_mode` — no JSON files.
- `src/ota_updater.cpp`: polls GitHub Releases for a newer SemVer tag, downloads `firmware.bin` to the inactive
  OTA partition (`partitions.csv`), reboots, marks firmware valid after wifi connects (rollback protection).
- `include/config.h`: all tunables (pins, timeouts, OTA repo, display width).
- `include/github_root_cas.h`: embedded root CAs used to validate GitHub TLS for OTA downloads.
- `scripts/embed_assets.py` (pre-build): splits `assets/admin.html` around the `"{{active-stations}}"` and
  `{{display-mode}}` placeholders into prefix/mid/suffix byte arrays and gzips `startup.html` +
  `clean-stops.csv` (as JSON) into `include/generated_assets.h` (gitignored, regenerated on build).

Stop selection wire format: `stopId+lineId-directionId[-lineId-directionId...]`, comma-separated per stop.
Parsed by `oeffi::parseStopsQuery` (numeric IDs enforced, `+` arrives URL-decoded as space).

## Constraints and gotchas

- RAM is tight: stream large HTTPS responses through ArduinoJson filters (never buffer the full WL response),
  serve assets from PROGMEM, keep admin page placeholders as split arrays.
- OLED: 16 characters per line (`DISPLAY_CHARACTERS`), 4 text rows = 2 slots of 2 rows. Use
  `oeffi::utf8Truncate`/`utf8Length` — U8g2 handles UTF-8 glyphs (no umlaut transliteration needed anymore).
- `DisplayState::update(departures, mode)` returns a `DisplayFrame`; only `display.showFrame` touches hardware.
  Keep `lib/oeffi_core/` free of Arduino/hardware deps so `pio test -e native` keeps working (note: tests build
  with ArduinoJson, which is host-compatible).
- The admin page is injected in three parts: `ASSET_ADMIN_HTML_PREFIX` + stops JSON + `ASSET_ADMIN_HTML_MID` +
  display mode string + `ASSET_ADMIN_HTML_SUFFIX`. Both placeholders must exist in `assets/admin.html` or the
  build fails.
- NTP time (`configTime`) is required for OTA TLS cert validation; realtime polling skips CA checks.

## Running / checking

- Build/flash: `pio run -e esp32dev` / `pio run -e esp32dev -t upload`; monitor: `pio device monitor`.
- Native unit tests: `pio test -e native` (needs no hardware).
- CI: `.github/workflows/firmware.yml` builds the firmware; tagged `vX.Y.Z` releases attach `firmware.bin` for OTA.
- NixOS: `nix develop` provides `platformio-core`, `esptool`, `picocom` and the Python deps for the legacy
  api-proxy and `data-cleanup` tooling. esptool's insecure-flagged `ecdsa` dep is permitted via
  `allowInsecurePredicate` in `flake.nix`.
