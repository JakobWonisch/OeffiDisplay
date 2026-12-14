import asyncio
# does not work on esp32
# from datetime import datetime
# replaced with
import json
from time import ticks_ms, ticks_diff
# TODO: replace this with esp32 equivalent
import socket
import time

from constants import WEBSERVER_PORT, WEBSERVER_UPTIME_AFTER_RESTART_S, WEBSERVER_WIFI_NAME
from external.umlaut import remove_umlaut
from util.renderer import getRenderer
from util.networking import activateHotspot, connectWifi, deactivateHotspot
from util.persistence import loadDisplayMode, loadStops, saveCredentials, saveDisplayMode, saveStops
from util.stops import get_stops, sendStops

webpage = None
stops = None

def stopStringToStruct(stopString):
    plusSplit = stopString.split("+")
    
    if len(plusSplit) < 2:
        return None
    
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
    
def updateStops(stopsString):
    stops = stopsString.split(",")
    stopStructs = list(filter(lambda x: x is not None, map(stopStringToStruct, stops)))
    
    saveStops(stopStructs)

def updateWifi(wifiName, wifiPassword):
    saveCredentials(wifiName, wifiPassword)
    
    # connectWifi()

def updateDisplayMode(displayMode):
    saveDisplayMode(displayMode)

def getStops():
    global stops
    
    # gets stops to insert into webpage
    if stops is None:
        stops = get_stops()
        
    return stops

def placeSelectedStopsInWebpage(page):
    stops = loadStops()
    placeholder = "\"{{active-stations}}\""
    
    stopString = json.dumps(stops)
    
    page = page.replace(placeholder, stopString)

    return page

def placeDisplayModeInWebpage(page):
    displayMode = loadDisplayMode()
    placeholder = "{{display-mode}}"
    return page.replace(placeholder, displayMode)

def getWebpage():
    global webpage

    if webpage is None:
        with open("html/admin.html") as f:
            webpage = f.read()
        
    temp = placeSelectedStopsInWebpage(webpage)
    temp = placeDisplayModeInWebpage(temp)
    
    return temp.encode()

def getAttribute(attribute, request):
    m1 = "?"
    m2 = " HTTP"
    i1 = request.find(m1)
    i2 = request.find(m2)
    
    if i1 >= 0 and i1 < i2:
        value = request[(i1 + len(m1)):i2]
        
        attributes = value.split("&")
        
        for a in attributes:
            if a.startswith(attribute):
                return a[len(attribute):]
        
def sendWebpage(conn, request):
    stopsList = getAttribute("stops=", request)
    
    if stopsList is not None:
        updateStops(stopsList)
    
    wifiName = getAttribute("wifiName=", request)
    wifiPassword = getAttribute("wifiPassword=", request)
    
    if wifiName is not None and wifiPassword is not None:
        updateWifi(wifiName, wifiPassword)

    displayMode = getAttribute("displayMode=", request)

    if displayMode is not None:
        updateDisplayMode(displayMode)
    
    
    try:
        response = getWebpage()
        conn.send('HTTP/1.1 200 OK\n'.encode())
        conn.send('Content-Type: text/html\n'.encode())
        conn.send('Connection: close\n\n'.encode())
    except Exception as e:
        print("sending failed")
        print(e)
        return
    
    conn.sendall(response)
        
def sendStartup(conn):
    try:
        with open("html/startup.html") as f:
            webpage = f.read()
        response = webpage.encode()
        conn.send('HTTP/1.1 200 OK\n'.encode())
        conn.send('Content-Type: text/html\n'.encode())
        conn.send('Connection: close\n\n'.encode())
    except Exception as e:
        print("sending failed")
        print(e)
        return
    
    conn.sendall(response)
    conn.close()
    
    time.sleep(1)
        
    print("closing down config server")
    deactivateHotspot()
    connectWifi()
    
def drawWifiInfo(countdown, keepOpen):
    renderer = getRenderer()
    
    countdownString = '' if countdown is None else ('(' + str(countdown) + 's)')
    
    if keepOpen is not None and keepOpen:
        countdownString = ''
    
    renderer.clear()
    renderer.drawLine(0, [
        f"WIFI{countdownString}:",
        remove_umlaut(WEBSERVER_WIFI_NAME)
    ])
    renderer.drawLine(1, [
        "IP:",
        "192.168.0.1",
    ])
    renderer.show()
    
async def serve():
    activateHotspot()
    
    renderer = getRenderer()
    initialMs = ticks_ms()
    keepOpen = False
    
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.setblocking(False)
    s.bind(('', WEBSERVER_PORT))
    s.listen(5)

    print("config server listening")
    
    drawWifiInfo(None, None)
    
    while True:
        try:
            conn, addr = s.accept()
        except KeyboardInterrupt:
            break
        except:
            # print("no connection")
            currentMs = ticks_ms()
            diff = ticks_diff(currentMs, initialMs) / 1000
            drawWifiInfo(round(WEBSERVER_UPTIME_AFTER_RESTART_S - diff), keepOpen)
            
            if not keepOpen and diff >= WEBSERVER_UPTIME_AFTER_RESTART_S:
                # TODO: enable low power sleep mode for update loop
                print("closing down config server")
                s.close()
                deactivateHotspot()
                connectWifi()
                return
                
            await asyncio.sleep(1)
            continue
        
        keepOpen = True

        conn.setblocking(False)
        conn.settimeout(30.0)
        print('Got a connection from %s' % str(addr))
        
        try:
            request = conn.recv(1024)
            request = str(request)
        except:
            print("request error")
            conn.close()
            continue
        
        print("request: " + request)
        
        m1 = "GET "
        m2 = " HTTP"
        i1 = request.find(m1)
        i2 = request.find(m2)
        
        if i1 >= 0 and i1 < i2:
            value = request[(i1 + len(m1)):i2]
        else:
            print("no path found")
            continue
        
        if value.startswith("/stops"):
            sendStops(conn)
        elif value.startswith("/start"):
            sendStartup(conn)
            s.close()
            return
        else:
            sendWebpage(conn, request)
        
        conn.close()
