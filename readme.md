# Setup

To set up the wifi connection and stops the Öffi Display exposes a wifi hotspot and web server in the first few minutes
after startup.

1. Turn on the Öffi Display by plugging it in
2. Connect to the "Öffi Display" wifi hotspot
3. Navigate to "http://192.168.0.1" in your browser
4. Update stations and wifi settings

# Development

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