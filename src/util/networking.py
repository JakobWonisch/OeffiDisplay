import network
from constants import WEBSERVER_WIFI_NAME
from util.persistence import loadCredentials

def connectWifi():
    credentials = loadCredentials()
    
    if credentials is None:
        print("no wifi credentials available, not connected")
    
    name = credentials["name"]
    password = credentials["password"]
    
    if name is None or password is None:
        print("missing wifi credentials, not connected")
    
    print(f"connecting to {name}")
    ap = network.WLAN(network.WLAN.IF_AP)
    ap.active(False)
    
    ap = network.WLAN(network.WLAN.IF_STA)
    ap.active(True)
    
    ap.connect(name, password)
    
    while not ap.isconnected():
        print(f"connection to {name} failed, retrying")
        
        # busy wait
        c = 0
        for i in range(100000):
            c += 1
        
    print(f"connected {name}")

def activateHotspot():
    ap = network.WLAN(network.WLAN.IF_STA)
    ap.active(False)
    
    ap = network.WLAN(network.WLAN.IF_AP) # create access-point interface
    ap.config(ssid=WEBSERVER_WIFI_NAME, password="", security=0)              # set the SSID of the access point
    ap.config(max_clients=10)             # set how many clients can connect to the network
    ap.ifconfig(('192.168.0.1', '255.255.255.0', '192.168.0.1', '8.8.8.8'))
    ap.active(True)                       # activate the interface
    print(f"wifi hotspot {WEBSERVER_WIFI_NAME} started")
    print("address is 192.168.0.1") 

def deactivateHotspot():
    ap = network.WLAN(network.WLAN.IF_AP) # create access-point interface
    ap.active(False)                       # activate the interface
