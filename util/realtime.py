import requests

class Departure:
    def __init__(self, line, direction, countdown):
        self.line = line
        self.direction = direction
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
                result.append(Departure(l["name"], l["towards"], d["departureTime"]["countdown"]))
                # result.append(Departure(d["vehicle"]["name"], d["vehicle"]["towards"], d["departureTime"]["countdown"]))

    return result