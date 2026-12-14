# Öffi Display

ESP32 firmware (C++ / PlatformIO) for displaying live Wiener Linien departures on an SH1106 128×64 OLED display.

## Setup

On startup the Öffi Display exposes a Wi-Fi hotspot and admin web server for 90 seconds (and stays open once a browser connects):

1. Turn on the Öffi Display by plugging it in
2. Connect to the `Öffi Display` Wi-Fi hotspot
3. Navigate to `http://192.168.0.1` in your browser
4. Select stations/lines and Wi-Fi settings, then click **Starten**

Once connected to Wi-Fi, the admin UI remains accessible on your LAN at `http://oeffi.local`.

## Architecture

- **Direct Wiener Linien HTTPS polling:** Queries `https://www.wienerlinien.at/ogd_realtime/monitor` directly using `ArduinoJson` streaming filters, eliminating the need for the external Flask proxy in `api-proxy/`.
- **Embedded compressed assets:** `scripts/embed_assets.py` bundles `assets/admin.html`, `assets/startup.html` (gzipped), and `assets/clean-stops.csv` (converted to `stops.json.gz`, ~62 KB) directly into the firmware binary.
- **Auto-pull OTA updates:** Checks GitHub Releases (`JakobWonisch/OeffiDisplay`) 15 seconds after connecting to Wi-Fi and every 6 hours thereafter (or on demand from the admin page). If a newer SemVer release tag (`vX.Y.Z`) contains a `firmware.bin` asset, it downloads, flashes to the inactive OTA partition (`partitions.csv`), and reboots with automatic rollback protection.

## Development (PlatformIO)

Install [PlatformIO](https://platformio.org/) (`pip install platformio` or the VS Code extension):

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
