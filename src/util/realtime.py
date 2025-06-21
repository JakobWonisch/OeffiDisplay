import asyncio
import requests

from constants import REALTIME_INTERVAL_S, REALTIME_MESSAGE_LINE_ID
from util.persistence import loadStops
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
    data = { "stopId": stop_ids, "aArea": 1,  }
    response = requests.get('https://www.wienerlinien.at/ogd_realtime/monitor?', params=data)
    
    if response.status_code != 200:
        return []

    result = []

    j = response.json()
    monitors = j["data"]["monitors"]

    for m in monitors:
        for l in m["lines"]:
            # todo: check if line was selected for display
            # select the next two departures at the max
            for d in l["departures"]["departure"][:2]:
                result.append(Departure(l["name"], l["towards"], l["direction"], d["departureTime"]["countdown"]))
                # result.append(Departure(d["vehicle"]["name"], d["vehicle"]["towards"], d["departureTime"]["countdown"]))

    return result

async def updateData():
    renderer = DebugRenderer()
    # TODO: use this for esp32
    # renderer = DisplayRenderer()
    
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