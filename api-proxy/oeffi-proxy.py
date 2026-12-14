# since the esp32 can't handle large api responses due to its RAM limitations
# this api proxy sends the request to the wiener linien api and extracts only
# the relevant departures.

from flask import Flask, request
import requests

app = Flask(__name__)

WIENER_LINIEN_MONITOR_URL = 'https://www.wienerlinien.at/ogd_realtime/monitor'


def stopStringToStruct(stopString):
    plusSplit = stopString.split("+")
    dashSplit = plusSplit[1].split("-")
    directions = []
    
    index = 0
    while index + 1 < len(dashSplit):
        directions.append({
            "lineId": dashSplit[index],
            "directionId":  dashSplit[index + 1],
        })
        
        index += 2
    
    return {
        "stopId": plusSplit[0],
        "directions": directions
    }
    
def getStops(stopsString):
    stops = stopsString.split(",")
    stopStructs = list(map(stopStringToStruct, stops))
    return stopStructs

@app.route("/oeffi", methods=["GET"])
def proxyOeffi():
    stopString = request.args.get('stops')
    
    if not stopString:
        return {"error": "missing stops parameter"}, 400
    
    try:
        stops = getStops(stopString)
    except IndexError:
        app.logger.warning("invalid stops parameter: %s", stopString)
        return {"error": "invalid stops parameter"}, 400
    
    stopIds = list(map(lambda x: x["stopId"], stops))
    directions = {}
    for stop in stops:
        directions[stop["stopId"]] = stop["directions"]
    
    data = { "stopId": stopIds, "aArea": 1,  }
    try:
        response = requests.get(WIENER_LINIEN_MONITOR_URL, params=data, timeout=10)
        response.raise_for_status()
        j = response.json()
    except (requests.RequestException, ValueError):
        app.logger.exception("Wiener Linien request failed for stops %s", stopString)
        return {"error": "Wiener Linien request failed"}, 502
    
    message = j.get("message") or {}
    if message.get("messageCode") != 1:
        app.logger.warning("Wiener Linien message for stops %s: %s", stopString, message)
    
    monitors = (j.get("data") or {}).get("monitors")
    if monitors is None:
        app.logger.error("Wiener Linien response without monitors for stops %s: %s", stopString, message)
        return {"error": "Wiener Linien response without monitors"}, 502

    result = []
    
    # find diva for stop to filter out unnecessary directions
    divas = {}
    for m in monitors:
        props = m["locationStop"]["properties"]
        stopId = props["attributes"]["rbl"]
        
        if str(stopId) in stopIds:
            diva = props["name"]
            divas[diva] = stopId

    for m in monitors:
        diva = m["locationStop"]["properties"]["name"]
        
        if diva not in divas:
            continue
        
        stop = divas[diva]
        
        if stop is None or str(stop) not in directions:
            continue
        
        lines = directions[str(stop)]
        
        for l in m["lines"]:
            lId = str(l["lineId"])
            lDirectionId = str(l["richtungsId"])
            isWanted = len(list(filter(lambda x: lId == x["lineId"] and lDirectionId == x["directionId"], lines))) > 0
            
            if not isWanted:
                continue
            
            for d in l["departures"]["departure"][:2]:
                result.append({
                    "line": l["name"],
                    "direction": l["towards"],
                    "trip": l["direction"],
                    "countdown": d["departureTime"]["countdown"]
                    })

    return result