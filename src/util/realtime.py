import asyncio
# does not work on esp32
# import requests
import urequests
from util.networking import connectWifi

from constants import REALTIME_INTERVAL_S, REALTIME_MESSAGE_LINE_ID, REALTIME_PROXY_BASE_URL, WEBSERVER_UPTIME_AFTER_RESTART_S
from util.persistence import loadCredentials, loadStops

class Departure:
    # trip is "H" (hin) or "R" (retour) to group vehicles of the same line with different destinations together
    def __init__(self, line, direction, trip, countdown):
        self.line = line
        self.direction = direction
        self.trip = trip
        self.countdown = countdown

    def __str__(self):
        return str(self.line) + " " + str(self.direction) + "   " + str(self.countdown)

def encodeStop(stop):
    directionString  = '-'.join(map(lambda x: f"{x["lineId"]}-{x["directionId"]}", stop["directions"]))
    
    return f"{stop["stopId"]}%2B{directionString}"

def get_realtime(stopsList):
    encodedStops = list(map(encodeStop, stopsList))
    params = "stops=" + '%2C'.join(encodedStops)
    
    try:
        response = urequests.get(f"{REALTIME_PROXY_BASE_URL}/oeffi?{params}")
        
        if response.status_code != 200:
            return []

        j = response.json()

        result = list(map(lambda x: Departure(x["line"], x["direction"], x["trip"], x["countdown"]), j))

        return result
    except:
        print("no network connection")
        return []

async def updateData(renderer):
    # connectWifi()
    # need to wait until wifi connection is triggered by admin server.
    # requests just hanged without this.
    safetyMarginSeconds = 2
    await asyncio.sleep(WEBSERVER_UPTIME_AFTER_RESTART_S + safetyMarginSeconds)
    
    while True:
        stopsList = list(filter(lambda x: x["stopId"] != "", loadStops()))
        
        if stopsList is None or len(stopsList) == 0:
            renderer.updateDepartures([
                Departure(
                    REALTIME_MESSAGE_LINE_ID,
                    "Keine Station ausgewählt",
                    "H",
                    0
                )
            ])
        else:
            departures = get_realtime(stopsList)
            renderer.updateDepartures(departures)
            
        # TODO: use low power mode of esp32
        await asyncio.sleep(REALTIME_INTERVAL_S)

