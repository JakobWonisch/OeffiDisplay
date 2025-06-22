# does not work on esp32
# import csv

from constants import PERSISTENCE_PATH

class Stop:
    def __init__(self, id, name, diva):
        self.id = id
        self.name = name
        self.diva = diva

def get_stops():
    result = []
    with open(f"{PERSISTENCE_PATH}/clean-stops.csv") as csvfile:
        for x in csvfile:
            row = x.split(";")
            result.append(Stop(row[0], row[1], row[2]))

    return result

def sendStops(sock):
    sock.send("[".encode())
    
    with open(f"{PERSISTENCE_PATH}/clean-stops.csv") as csvfile:
        first = True
        for x in csvfile:
            row = x.split(";")

            sock.send(f"""
                {"" if first else ","}
            {{
                "name": "{row[1]}",
                "id": "{row[0]}"
            }}
            """.encode())
            
            first = False

    sock.send("]".encode())