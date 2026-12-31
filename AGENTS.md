# AGENTS.md

Guide for AI agents working on Öffi Display. See `readme.md` for the user-facing overview.

## What this is

Wiener Linien departure display in two hardware variants built from one repo:

- **wall** (`env:esp32dev`): ESP32 + SH1106 OLED, wall-powered, always on, admin AP at boot.
- **battery** (`env:xiao-esp32c3`): Seeed XIAO ESP32-C3 + 1.54" e-ink, battery-powered, deep
  sleep between display ticks (no Wi-Fi — departures render from an RTC cache), Wi-Fi
  fetch on an adaptive interval, reed switch triggers setup mode.

The firmware is C++ (Arduino framework) built with PlatformIO. `api-proxy/` is a legacy Flask
service kept for reference — the firmware calls the Wiener Linien realtime API directly over
HTTPS. `homebase/` is a Go service (scratch Docker image) handling stolen-mode Wi-Fi scan
beacons, hourly battery heartbeats (SQLite + ntfy overdue alerts), remote device config sync,
and a unified `/admin` web UI. `data-cleanup/` is an offline CPython
script turning Wiener Linien OGD CSVs into
`assets/clean-stops.csv`. `model/` holds STL files for the 3D-printed housing; `http/` holds a
sample API request.

## Variants (`platformio.ini`, `src/`)

Shared code lives at the top level of `src/`; variant-specific code lives in `src/wall/` and
`src/battery/`, selected per env via `build_src_filter` (`-<battery/>` or `-<wall/>`). Each env
defines `-DVARIANT_WALL` / `-DVARIANT_BATTERY`; `include/config.h` dispatches to
`include/config_wall.h` / `include/config_battery.h` and holds shared constants (AP, mDNS,
OTA repo, display width). `include/display.h` declares the one `Display` interface both
variants implement (`src/<variant>/display.cpp`).

- `src/admin_server.cpp`: open AP "Öffi Display" at 192.168.0.1, `WebServer` on port 80; also
  reachable at `http://oeffi.local` (mDNS) once on wifi. Routes: `/` (GET+POST, admin page;
  applies `?stops=`, `?displayMode=`, `?quietStart=`/`quietEnd=`/`quietInterval=`,
  `wifiName=`/`wifiPassword=` args), `/stops` (gzipped stop catalogue JSON), `/start`,
  `/quiet` (quiet-time JSON), `/ota/status` (version + repo + `variant`), `/ota/check` (POST),
  `/auth` (enable/set the admin password). Once a password is configured
  (`auth_en`/`auth_pw`), all routes require HTTP basic auth. Admin page sections tagged
  `data-variant="wall|battery"` are hidden when they don't match `VARIANT_NAME`
  (per-variant config header), so variant-specific controls stay off the wrong device.
- `src/networking.cpp`, `src/realtime_client.cpp`, `src/persistence.cpp`, `src/ota_updater.cpp`,
  `src/clock.cpp`: shared (Preferences/NVS keys `stops`, `wifi_ssid`/`wifi_pass`, `disp_mode`,
  `qt_start`/`qt_end`/`qt_int`, `fine_ref`, `auth_en`/`auth_pw`; `clock.cpp` wraps
  `configTzTime` with the `TZ_STRING` rule for
  Europe/Vienna — quiet time and OTA TLS both need real local time).
- `lib/oeffi_core/`: platform-independent logic — `display_state.cpp` (paging: two-lines,
  one-line, and two-lines-all-departures ("x und y" countdown pairs) modes for the stateful
  `DisplayState`, plus stateless `departureRows()` for the
  RTC-driven e-ink paging — each row carries `countdown` + `countdownNext`), `wiener_linien_parser.cpp` (DIVA matching + departure extraction),
  `stop_parser.cpp` (stop query/JSON), `semver.cpp` (OTA version compare),
  `quiet_time.cpp` (`isQuietTime` wrap-around window check, `isDailyOtaDue` once-per-day
  helper, `selectRefreshIntervalSec` adaptive fetch pacing). Unit-tested on the
  host (`test/test_core`, `pio test -e native`).

### Wall variant flow (`src/wall/main.cpp`)

`setup()` / `loop()` state machine: `AP_SETUP` -> `WIFI_CONNECTING` -> `RUNNING`. AP closes
after `AP_UPTIME_AFTER_BOOT_MS` unless a client connected. OLED is
`U8G2_SH1106_128X64_NONAME_F_HW_I2C` (SDA 21 / SCL 22, `DISPLAY_ROTATION`). Polls the WL
monitor every `REALTIME_INTERVAL_MS` — stretched to `quiet.intervalMin` minutes inside the
configured quiet window. OTA checks after `OTA_INITIAL_DELAY_MS`, every
`OTA_CHECK_INTERVAL_MS` (6 h), and once daily at `OTA_DAILY_CHECK_MIN` (03:00 local).

### Battery variant flow (`src/battery/main.cpp`)

Single-pass wake cycle in `runWakeCycle()` (no `loop()` work; `setup()` wraps it so the
`NO_SLEEP_TEST` build can replay cycles without deep sleep): bump RTC boot counter → resume the
panel (`init(initial=false)` keeps the retained image; only cold boot shows the version
splash) → if reed switch closed / GPIO wakeup cause / no Wi-Fi creds → setup portal
(`SETUP_PORTAL_MAX_MS` hard cap; with saved creds the reed switch prefers a LAN portal on the
configured Wi-Fi and only falls back to the hotspot when unreachable; a manual OTA check can
be handed off to STA mode) → evaluate quiet time → if a fetch is due
(time-paced via `fetchElapsedUs` like the OTA/full-refresh timers — the interval is adaptive:
`COARSE_REFRESH_INTERVAL_SEC` (60 s), or the configurable fine interval `fine_ref`
(default 30 s, clamped `FINE_REFRESH_MIN/MAX_SEC`) while a departure is within
`FINE_REFRESH_THRESHOLD_MIN` — or every wake
during quiet time) connect Wi-Fi, resync the clock and refresh the RTC departure cache
(stolen mode also rides on these fetch wakes) →
advance the RTC paging state and repaint only the changed field windows → maybe daily OTA →
deep sleep. Sleep length: `quiet.intervalMin` minutes during quiet time, else
`IDLE_WAKE_INTERVAL_US` (60 s) when nothing is displayed, else `WAKE_INTERVAL_US` (15 s).

Quiet time (shared, NVS `qt_start`/`qt_end`/`qt_int`, admin-configurable): a daily window —
default 01:00-05:00 — during which both variants only check for departures every
`intervalMin` minutes (default 15). Evaluated via `oeffi::isQuietTime`; the battery variant
falls back to an RTC-carried local-time estimate (`estClockUs`, ticked by the slept interval,
seeded by `syncLocalClock` after each NTP sync) when POSIX `time()` is unsynced after a wake.

- `src/battery/power.cpp`: `RTC_DATA_ATTR` state survives deep sleep — cached Wi-Fi
  BSSID/channel for fast connect (skips the scan; falls back + re-caches on failure),
  accumulated-sleep pacing for the Wi-Fi fetch (`fetchElapsedUs` vs the adaptive interval),
  the once-a-day OTA check (`lastOtaDayKey` vs `isDailyOtaDue`, failure just retries next
  day), the last-fetch wall-clock for the footer (`lastRefreshSecOfDay`), and e-ink
  full-refresh maintenance, the departure cache (remaining-µs countdowns decremented each wake by the
  slept interval — bounded by `lastSleepUs`, the interval `sleepDeep` last requested — so
  they work whether or not `esp_timer` tracks deep sleep; `loadDepartures` drops elapsed
  ones so a row moves to the one after next), the `estClockUs` local-clock estimate,
  row-display paging indices, and the marked-valid firmware version for OTA rollback
  protection. RTC layout changes need a `RTC_MAGIC` bump.
- Reed switch: GPIO3 (XIAO D1, RTC-capable — must stay on GPIO0-5) wired to GND; closed = LOW.
  Wake via `esp_deep_sleep_enable_gpio_wakeup(..., ESP_GPIO_WAKEUP_GPIO_LOW)` — the C3 has no
  ext0/ext1 on this core. Wake is only armed while the switch is open, otherwise it would fire
  immediately; an external pull-up is recommended.
- `src/battery/display.cpp`: `Display` wraps `GxEPD2_BW<GxEPD2_154_D67>` — Waveshare 1.54"
  200x200 b/w (SSD1681) on HW SPI (SCK=GPIO8, MOSI=GPIO10; CS=20, DC=21, RST=7, BUSY=6 — the
  UART0 pins are free because Serial runs over USB-CDC). Text via `U8G2_for_Adafruit_GFX`
  (`u8g2_font_10x20_tf`, has umlauts; 10px wide). Three departure slots per page
  (`EINK_SLOTS_PER_PAGE`), each two text rows: line + right-aligned minutes on top
  (minutes render as "4 und 15" — next plus the one after), destination below, plus a
  6px footer strip with last-fetch time (left) and firmware version (right). The last-rendered field strings live in an `RTC_DATA_ATTR` snapshot, so
  `showDepartureRows` only repaints the field rectangles that changed — minute ticks share
  one vertical strip window (destinations extend under it and get clipped-redrawn);
  ≥4 dirty windows collapse into one full-area partial refresh;
  `requestFullRefresh()` arms the full anti-ghosting waveform for the next render.
  `hibernate()` drives bus-idle levels and holds the panel pins through deep sleep
  (`gpio_hold_en` + `gpio_deep_sleep_hold_en`) so floating SPI can't corrupt panel RAM;
  the first render of each wake also re-syncs the "previous" RAM via
  `nextPageToPrevious()`. Call `display.hibernate()` before deep sleep.
- OTA needs NTP time for GitHub TLS cert validation; `runDailyOtaCheck` calls
  `oeffi_clock::syncTime(NTP_SYNC_TIMEOUT_MS)` first. Regular fetch wakes also do a short
  `syncTime(TIME_SYNC_TIMEOUT_MS)` to feed the quiet-time clock.
- `src/battery/theft.cpp`: stolen mode. If the configured Wi-Fi is unreachable for
  `STOLEN_AFTER_MISSES` consecutive wakes, the device wakes every
  `STOLEN_WAKE_INTERVAL_US`, scans networks, reconnects if home Wi-Fi reappears, else POSTs
  the scan (BSSIDs/SSIDs/RSSI/channel) to `HOMEBASE_URL/v1/beacon` over the first usable open
  network. APs that connect but can't deliver (captive portal, filtered egress, server down)
  are BSSID-blacklisted for `STOLEN_BLACKLIST_US` in RTC memory. Only HTTP 204 counts as
  delivered (portal 200s must not fake success). `homebase/` holds the Go backend.

## Build / release

- `scripts/embed_assets.py` (pre-build): splits `assets/admin.html` around the
  `"{{active-stations}}"` and `{{display-mode}}` placeholders into prefix/mid/suffix byte arrays
  and gzips `startup.html` + `clean-stops.csv` (as JSON) into `include/generated_assets.h`
  (gitignored, regenerated on build).
- `scripts/env_flags.py` (pre-build): appends `-D` flags for `FIRMWARE_VERSION`,
  `HOMEBASE_URL`, `HOMEBASE_TOKEN`, `HEARTBEAT_URL` from same-named env vars (CI sets them from the git
  tag / `Deploy` environment variables+secrets on release tags; local builds use the config.h defaults). Do NOT use
  `PLATFORMIO_BUILD_FLAGS` for this — it replaces `build_flags` wholesale.
- OTA assets: releases attach `firmware-wall.bin`, `firmware-battery.bin`, and `firmware.bin`
  (wall copy kept for pre-split devices still looking for that name). Each env sets
  `OTA_ASSET_NAME` accordingly.
- NEVER move or delete a pushed `v*` tag — releases are tag-triggered and a taken version
  number is final. If the wrong commit got tagged, leave it and tag the next version.
- `[common]` in platformio.ini holds flags shared by the ESP envs; keep Arduino settings out of
  `[env]` so `env:native` stays clean.

Stop selection wire format: `stopId+lineId-directionId[-lineId-directionId...]`, comma-separated
per stop. Parsed by `oeffi::parseStopsQuery` (numeric IDs enforced, `+` arrives URL-decoded as
space).

## Constraints and gotchas

- RAM is tight: stream large HTTPS responses through ArduinoJson filters (never buffer the full
  WL response), serve assets from PROGMEM, keep admin page placeholders as split arrays.
- OLED: 16 characters per line (`DISPLAY_CHARACTERS`), 4 text rows = 2 slots of 2 rows. Use
  `oeffi::utf8Truncate`/`utf8Length` — U8g2 handles UTF-8 glyphs (no umlaut transliteration
  needed anymore).
- `DisplayState::update(departures, mode)` returns a `DisplayFrame`; only `display.showFrame`
  touches hardware. Keep `lib/oeffi_core/` free of Arduino/hardware deps so `pio test -e native`
  keeps working (note: tests build with ArduinoJson, which is host-compatible).
- The admin page is injected in three parts: `ASSET_ADMIN_HTML_PREFIX` + stops JSON +
  `ASSET_ADMIN_HTML_MID` + display mode string + `ASSET_ADMIN_HTML_SUFFIX`. Both placeholders
  must exist in `assets/admin.html` or the build fails.
- Battery: Wi-Fi connect is the dominant power draw — keep the RTC BSSID/channel cache working;
  every flash write (mark-valid, NVS) costs energy, so avoid `WiFi.persistent(true)`.
- Stolen mode trades battery for recoverability (minute-wake scanning is expensive — fine,
  it's a theft scenario). `esp_timer_get_time()` survives deep sleep and backs the blacklist
  expiry; blacklist/miss state lives in `RTC_DATA_ATTR`, so a power-cycled device simply
  re-arms after `STOLEN_AFTER_MISSES` wakes.

## Running / checking

- Build/flash wall: `pio run -e esp32dev` / `-t upload`; battery: `pio run -e xiao-esp32c3` /
  `-t upload`; both: `pio run`. Monitor: `pio device monitor`.
- Native unit tests: `pio test -e native` (needs no hardware).
- CI: `.github/workflows/firmware.yml` builds both envs; tagged `vX.Y.Z` releases attach the
  firmware binaries for OTA.
- NixOS: `nix develop` provides `platformio-core`, `esptool`, `picocom` and the Python deps for
  the legacy api-proxy and `data-cleanup` tooling. esptool's insecure-flagged `ecdsa` dep is
  permitted via `allowInsecurePredicate` in `flake.nix`.
