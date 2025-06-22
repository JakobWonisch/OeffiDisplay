
from constants import PERSISTENCE_CREDENTIALS_NAME, PERSISTENCE_PATH, PERSISTENCE_STOPS_NAME
import json

def saveStops(stopIds):
    with open(f"{PERSISTENCE_PATH}/{PERSISTENCE_STOPS_NAME}", "w+") as f:
        try:
            data = json.load(f)
        except:
            data = {}

        data["stopIds"] = stopIds

        # does not work on esp32 
        # json.dump(data, f, indent=4)
        json.dump(data, f)

def loadStops():
    with open(f"{PERSISTENCE_PATH}/{PERSISTENCE_STOPS_NAME}", "r") as f:
        try:
            data = json.load(f)
        except:
            return []
        
        if data["stopIds"] is None:
            return []
        
        return data["stopIds"]
    
def saveCredentials(name, password):
    with open(f"{PERSISTENCE_PATH}/{PERSISTENCE_CREDENTIALS_NAME}", "w+") as f:
        try:
            data = json.load(f)
        except:    
            data = {}
        
        data["name"] = name
        data["password"] = password
        
        # does not work on esp32 
        # json.dump(data, f, indent=4)
        json.dump(data, f)

def loadCredentials():
    with open(f"{PERSISTENCE_PATH}/{PERSISTENCE_CREDENTIALS_NAME}", "r") as f:
        try:
            data = json.load(f)
        except:
            return None
        
        return data