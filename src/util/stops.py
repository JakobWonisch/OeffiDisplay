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
        r = map(lambda x: x.split(";"), csvfile.readlines())

        for row in r:
            result.append(Stop(row[0], row[1], row[2]))

    return result