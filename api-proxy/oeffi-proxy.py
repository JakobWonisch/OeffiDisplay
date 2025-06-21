# since the esp32 can't handle large api responses due to its RAM limitations
# this api proxy sends the request to the wiener linien api and extracts only
# the relevant departures.

from flask import Flask, request
import requests

app = Flask(__name__)

@app.route("/oeffi", methods=["GET"])
def proxyOeffi():
    stopIds = request.args.to_dict(flat=False).get('stopId')

    data = { "stopId": stopIds, "aArea": 1,  }
    response = requests.get('https://www.wienerlinien.at/ogd_realtime/monitor?', params=data)
    
    if response.status_code != 200:
        return []

    result = []

    j = response.json()
    monitors = j["data"]["monitors"]

    for m in monitors:
        for l in m["lines"]:
            for d in l["departures"]["departure"][:2]:
                result.append({
                    "line": l["name"],
                    "direction": l["towards"],
                    "trip": l["direction"],
                    "countdown": d["departureTime"]["countdown"]
                    })

    return result