import asyncio
# does not work on esp32
# import requests
from util.renderer import getRenderer
import urequests
from util.networking import connectWifi, wifiConnected

from constants import DISPLAY_CHARACTERS, REALTIME_INTERVAL_S, REALTIME_MESSAGE_LINE_ID, REALTIME_PROXY_BASE_URL, WEBSERVER_UPTIME_AFTER_RESTART_S
from util.persistence import loadCredentials, loadDisplayMode, loadStops

class Departure:
    # trip is "H" (hin) or "R" (retour) to group vehicles of the same line with different destinations together
    def __init__(self, line, direction, trip, countdown):
        self.line = line
        self.direction = direction
        self.trip = trip
        self.countdown = countdown

    def __str__(self):
        return str(self.line) + " " + str(self.direction) + "   " + str(self.countdown)

class RealtimeError(Exception):
    pass

def encodeStop(stop):
    directionString  = '-'.join(map(lambda x: f"{x["lineId"]}-{x["directionId"]}", stop["directions"]))
    
    return f"{stop["stopId"]}%2B{directionString}"

def get_realtime(stopsList):
    encodedStops = list(map(encodeStop, stopsList))
    params = "stops=" + '%2C'.join(encodedStops)
    
    try:
        response = urequests.get(f"{REALTIME_PROXY_BASE_URL}/oeffi?{params}")
    except Exception as e:
        print("realtime request failed: " + str(e))
        raise RealtimeError("no connection")
    
    try:
        if response.status_code != 200:
            print("realtime proxy returned " + str(response.status_code))
            raise RealtimeError("proxy HTTP " + str(response.status_code))

        j = response.json()

        return list(map(lambda x: Departure(x["line"], x["direction"], x["trip"], x["countdown"]), j))
    except RealtimeError:
        raise
    except Exception as e:
        print("invalid realtime response: " + str(e))
        raise RealtimeError("bad response")
    finally:
        response.close()

async def updateData():
    renderer = getRenderer()
    
    while True:
        if not wifiConnected():
            await asyncio.sleep(REALTIME_INTERVAL_S)
            continue
        
        stopsList = list(filter(lambda x: x["stopId"] != "", loadStops()))
        
        if stopsList is None or len(stopsList) == 0:
            renderer.clear()
            renderer.drawLine(0, [
                    "Keine Station",
                    "ausgewaehlt",
                ])
            renderer.show()
        else:
            try:
                departures = get_realtime(stopsList)
            except RealtimeError as e:
                renderer.renderError(["Loading failed", str(e)[:DISPLAY_CHARACTERS]])
            else:
                renderer.updateDepartures(departures, loadDisplayMode())
            
        # TODO: use low power mode of esp32
        await asyncio.sleep(REALTIME_INTERVAL_S)

