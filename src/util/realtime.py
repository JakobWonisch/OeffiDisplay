import asyncio
# does not work on esp32
# import requests
import urequests
from util.networking import connectWifi

from constants import REALTIME_INTERVAL_S, REALTIME_MESSAGE_LINE_ID
from util.persistence import loadCredentials, loadStops
from util.renderer import DebugRenderer, DisplayRenderer

class Departure:
    # trip is "H" (hin) or "R" (retour) to group vehicles of the same line with different destinations together
    def __init__(self, line, direction, trip, countdown):
        self.line = line
        self.direction = direction
        self.trip = trip
        self.countdown = countdown

    def __str__(self):
        return str(self.line) + " " + str(self.direction) + "   " + str(self.countdown)

def get_realtime(stop_ids):
    params = '&'.join(map(lambda x: 'stopId=' + x, stop_ids))
    try:
        response = urequests.get(f"http://www.hierwonisch.at:9015/oeffi?{params}")
        
        if response.status_code != 200:
            return []

        j = response.json()

        result = list(map(lambda x: Departure(x["line"], x["direction"], x["trip"], x["countdown"]), j))

        return result
    except:
        print("no network connection")
        return []

async def updateData():
    renderer = DebugRenderer()
    # TODO: use this for esp32
    # renderer = DisplayRenderer()
    
    # connectWifi()
    
    while True:
        stopsList = list(filter(lambda x: x != "", loadStops()))
        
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

