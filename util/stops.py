import csv

from constants import PERSISTENCE_PATH

class Stop:
    def __init__(self, id, name, diva):
        self.id = id
        self.name = name
        self.diva = diva

def get_stops():
    # TODO: clean up data to remove empty stops, duplicates, etc.
    result = []
    with open(f"{PERSISTENCE_PATH}/wienerlinien-ogd-haltepunkte.csv", newline='') as csvfile:
        r = csv.reader(csvfile, delimiter=';')

        for row in r:
            result.append(Stop(row[0], row[2], row[1]))

    return result