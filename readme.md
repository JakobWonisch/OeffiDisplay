# Öffi Display

A small desk display that shows live departure times of Vienna's public transport ("Öffis", Wiener Linien) for a few
user-selected stops, lines and directions. It runs MicroPython on an ESP32 driving a 128x64 SH1106 OLED and sits in a
3D-printed housing shaped like a tram stop sign ("Straba" = Straßenbahn).

## How it works

```
Wiener Linien realtime API  <--  api-proxy (Flask, Docker)  <--  ESP32 (MicroPython)  -->  SH1106 OLED
  ogd_realtime/monitor            /oeffi?stops=...                 polls every 5 s            2 departures per page
```

1. **Boot / config mode** (`src/util/admin_server.py`): the ESP32 opens an open wifi hotspot "Öffi Display"
   (192.168.0.1) and serves a config page for 90 s (`WEBSERVER_UPTIME_AFTER_RESTART_S`). If someone connects, it stays
   open until "Starten" (`/start`) is pressed. Selected stops/directions and wifi credentials are saved as JSON in
   `src/data/`.
2. **Run mode**: the hotspot shuts down, the device joins the configured wifi (`src/util/networking.py`) and
   `src/util/realtime.py` polls the proxy every `REALTIME_INTERVAL_S` seconds.
3. **Proxy** (`api-proxy/oeffi-proxy.py`): the ESP32 doesn't have enough RAM for the full Wiener Linien response, so
   the proxy queries `https://www.wienerlinien.at/ogd_realtime/monitor`, keeps only the wanted line/direction pairs
   and returns at most 2 departures each as a small JSON list (`line`, `direction`, `trip`, `countdown`). Stations are
   queried by DIVA (`api-proxy/stop-divas.csv` maps the selected stop id to its station), because the API only returns
   platforms that currently have departures.
4. **Rendering** (`src/util/renderer.py`): departures are grouped by line + trip, shown two per page, cycling
   through the next departures and then the next page. Umlauts are transliterated (ä -> ae) because the built-in
   font is ASCII only.

## Project structure

| Path | Contents |
| --- | --- |
| `src/` | MicroPython firmware; copy this folder's contents to the ESP32 root |
| `src/boot.py` | Entry point on every boot, calls `monitor.run()` |
| `src/monitor.py` | Runs admin server and realtime loop concurrently (`asyncio.gather`), shows errors on the OLED |
| `src/constants.py` | All config: hotspot name, timeouts, proxy URL, display width |
| `src/util/` | `admin_server`, `networking`, `realtime`, `renderer`, `persistence`, `stops` |
| `src/html/` | `admin.html` (stop/direction/wifi picker), `startup.html` (shown after "Starten") |
| `src/data/` | `clean-stops.csv` (stop catalogue), `stops.json` (selection), `wifi.json` (credentials, gitignored, created on first save) |
| `src/external/` | Vendored libs: SH1106 driver, font writer + Helvetica font, `urllib.parse`, umlaut helper |
| `api-proxy/` | Flask proxy + Dockerfile (see `api-proxy/readme.md`) |
| `data-cleanup/` | Wiener Linien OGD CSVs and `clean-stops.py`, which generates `clean-stops.csv` |
| `model/` | STL files of the 3D-printed housing (base, mast, display case, top) |
| `http/` | Example request against the Wiener Linien realtime API |

### Stop selection format

Selections travel as `stopId+lineId-directionId-lineId-directionId,...` (e.g. `?stops=4411+301-1-302-2`). This is
parsed by `stopStringToStruct` both on the device and in the proxy and stored as
`{"stops": [{"stopId": "...", "directions": [{"lineId": "...", "directionId": "..."}]}]}`.

### Regenerating the stop catalogue

Download the current Wiener Linien OGD CSVs into `data-cleanup/`, then:

```
cd data-cleanup
python clean-stops.py
cp clean-stops.csv ../src/data/clean-stops.csv
```

This also regenerates `api-proxy/stop-divas.csv` (redeploy the proxy afterwards).

Each output row is `stopId;stopName;lineId;lineName;directionId;directionName;...` (one stop per DIVA, with each
line's two end stations as direction names).

## Hardware

- ESP32 (generic, MicroPython v1.25)
- SH1106 128x64 I2C OLED on SCL = GPIO 22, SDA = GPIO 21 (display is flipped in software)

# Setup

To set up the wifi connection and stops the Öffi Display exposes a wifi hotspot and web server in the first few minutes
after startup.

1. Turn on the Öffi Display by plugging it in
2. Connect to the "Öffi Display" wifi hotspot
3. Navigate to "http://192.168.0.1" in your browser
4. Update stations and wifi settings

# Development

Deploy the contents of `src/` to the ESP32 (e.g. with Thonny or the Pymakr config in `src/pymakr.conf`). The
proxy URL is set in `REALTIME_PROXY_BASE_URL` in `src/constants.py`.

Python setup:

```
python -m venv venv
# activate venv
# linux
source venv/bin/activate
pip install -r requirements.txt
# use Thonny or similar to deploy to ESP32
```


Display library: https://github.com/robert-hh/SH1106?tab=readme-ov-file
Font rendering: https://github.com/peterhinch/micropython-font-to-py/tree/master
MicroPython: https://docs.micropython.org/en/latest/esp32/quickref.html#wlan

## MicroPython setup

https://micropython.org/download/ESP32_GENERIC/

```
esptool.py erase_flash
esptool.py --baud 460800 write_flash 0x1000 ESP32_GENERIC-20250415-v1.25.0.bin 
```


## TODO

- fix westbahnhof with stopid 36 not working

## Done

- prevent duplicate display if only one departure is available
- filter for lines and directions
- fix admin page freezing when sending stops again
- save and send directions with stops
- select stop, direction and line
- fix too much memory used when loading departures
- draw to oled display
- Store selected stations
- Fetch stored station times
- Display stored station times in pleasant loop
- Fit text to screen
- Connect to wifi
    - Reconnect to wifi on startup