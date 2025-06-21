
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



## TODO

- fix too much memory used when loading departures
- draw to oled display
- prevent duplicate display if only one departure is available

## Done

- Store selected stations
- Fetch stored station times
- Display stored station times in pleasant loop
- Fit text to screen
- Connect to wifi
    - Reconnect to wifi on startup