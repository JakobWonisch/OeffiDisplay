import csv

class Stop:
    def __init__(self, id, name):
        self.id = id
        self.name = name

def get_stops():
    result = []
    with open('data/wienerlinien-ogd-haltepunkte.csv', newline='') as csvfile:
        r = csv.reader(csvfile, delimiter=';')

        for row in r:
            result.append(Stop(row[0], row[2]))

    return result