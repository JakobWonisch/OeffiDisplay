# AGENTS.md

Guide for AI agents working on Öffi Display. See `readme.md` for the user-facing overview.

## What this is

ESP32 + SH1106 OLED desk display showing live Wiener Linien departures for selected stops. Three parts:

- `src/` — MicroPython firmware (runs on the device, not on CPython).
- `api-proxy/` — Flask service that trims the Wiener Linien realtime API response for the ESP32. Deployed with Docker.
- `data-cleanup/` — offline CPython script turning Wiener Linien OGD CSVs into `src/data/clean-stops.csv` and
  `api-proxy/stop-divas.csv`.

`model/` holds STL files for the 3D-printed housing; `http/` holds a sample API request.

## Firmware flow (`src/`)

`boot.py` -> `monitor.run()` -> `asyncio.gather(admin_server.serve(), realtime.updateData())`

- `util/admin_server.py`: open AP "Öffi Display" at 192.168.0.1, hand-rolled HTTP server on raw sockets.
  Routes: `/stops` (streams stop catalogue as JSON), `/start` (leave config mode), anything else serves
  `html/admin.html` and applies `?stops=` / `?wifiName=&wifiPassword=` query params. Closes after
  `WEBSERVER_UPTIME_AFTER_RESTART_S` unless a client connected.
- `util/networking.py`: AP on/off, STA connect (busy-wait retry loop).
- `util/realtime.py`: polls `REALTIME_PROXY_BASE_URL/oeffi?stops=...` with `urequests` every `REALTIME_INTERVAL_S`.
- `util/renderer.py`: `Renderer` paging logic; `DisplayRenderer` (OLED, I2C SCL 22 / SDA 21) and `DebugRenderer`
  (print only). A module-level `renderer` singleton is created at import time.
- `util/persistence.py`: JSON in `src/data/` (`stops.json`, `wifi.json`).
- `util/stops.py`: reads `data/clean-stops.csv` line by line (no `csv` module on MicroPython).
- `constants.py`: all tunables.

Stop selection wire format: `stopId+lineId-directionId[-lineId-directionId...]`, comma-separated per stop. The parser
`stopStringToStruct` is duplicated in `admin_server.py` and `api-proxy/oeffi-proxy.py`; keep both in sync.

The stop id is one representative platform (RBL) per station. The Wiener Linien API only returns monitors for platforms
with current departures, so the proxy maps stop id -> DIVA via `api-proxy/stop-divas.csv` and queries `diva=`; stop
ids missing from that file fall back to `stopId=...&aArea=1`.

## Constraints and gotchas

- MicroPython, not CPython: no `datetime`, `csv`, `abc`, `requests`, `json.dump(indent=...)`. Use `urequests`,
  `time.ticks_ms`, manual string parsing. Comments marked "does not work on esp32" document these.
- RAM is tight: stream large responses (see `sendStops`), cache file contents, and keep proxy responses small.
- OLED: 16 characters per line (`DISPLAY_CHARACTERS`), 4 text lines, ASCII font. Run text through
  `external.umlaut.remove_umlaut`.
- Paths are relative to the device filesystem root (`./data`, `html/...`), i.e. the contents of `src/` are copied
  to the ESP32 root.
- `src/external/` is vendored third-party code (SH1106 driver, font writer, generated Helvetica font); avoid editing.
- `src/data/wifi.json` holds wifi credentials; it is gitignored and created by `saveCredentials` on first save.
  `loadCredentials` returns `None` if it is missing.
- Code style: camelCase functions, 4-space indent, no tests or linter configured.

## Running / checking

- No automated tests. Syntax-check with `python -m py_compile` (firmware uses Python 3.12+ nested f-string quotes).
- Firmware needs real hardware (flash with `esptool.py`, deploy with Thonny/Pymakr). For logic-only work, swap the
  singleton in `util/renderer.py` to `DebugRenderer()`.
- Proxy locally: `cd api-proxy && pip install -r requirements.txt && flask --app oeffi-proxy run`, then
  `GET /oeffi?stops=4411%2B301-1`.
- Proxy deploy: see `api-proxy/readme.md` (Docker, host port 9015).
- Root `requirements.txt` is dev tooling only (esptool, font_to_py).
