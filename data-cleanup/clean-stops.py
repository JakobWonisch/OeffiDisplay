import csv

result = []
divas = {}

with open(f"wienerlinien-ogd-haltepunkte.csv", newline='') as csvfile:
        r = csv.reader(csvfile, delimiter=';')

        for row in r:
            stop = row[0]
            diva = row[1]
            stopText = row[2]
            
            if diva == "" or stop == "" or stopText == "" or stopText == "StopText":
                continue
            
            if diva in divas:
                continue
            
            divas[diva] = True
            result.append((stop, stopText, diva))

result.sort(key=lambda x: x[1])

with open("clean-stops.csv", "w+", newline="") as outfile:
    w = csv.writer(outfile, delimiter=";")
    
    w.writerows(result)