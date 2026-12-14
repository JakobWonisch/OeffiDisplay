import csv

# result: each row has stopId, stopText, lineA, lineAName, lineADirectionId, lineADirectionText, lineB, lineBName, lineBDirectionId, lineBDirectionText, ...
# group stops by diva, take one stopid
# stops: stopId -> stopText, diva
# divaStops: diva -> stopIds
# lines: lineId -> lineName
# lineDirections: line -> (direction1Id -> stopId), (direction2Id -> stopId)
# stopLines: stopId -> lines

result = []
stops = {}
divaStops = {}
lines = {}
lineDirections = {}
stopLines = {}

with open(f"wienerlinien-ogd-haltepunkte.csv", newline='') as csvfile:
        r = csv.reader(csvfile, delimiter=';')

        for row in r:
            stop = row[0]
            diva = row[1]
            stopText = row[2]
            
            if diva == "" or stop == "" or stopText == "" or stopText == "StopText":
                continue
            
            stops[stop] = [stopText, diva]

            if diva in divaStops:
                divaStops[diva].append(stop)
            else:
                divaStops[diva] = [stop]

with open(f"wienerlinien-ogd-linien.csv", newline='') as csvfile:
    r = csv.reader(csvfile, delimiter=';')
#         LineID;LineText;SortingHelp;Realtime;MeansOfTransport
# 301;U1;1;0;ptMetro
    for row in r:
        lineId = row[0]
        lineText = row[1]
        
        lines[lineId] = lineText


# collects stop with hightes seq number in each direction
workingLineStopsA = {}
workingLineStopsB = {}

with open(f"wienerlinien-ogd-fahrwegverlaeufe.csv", newline='') as csvfile:
        r = csv.reader(csvfile, delimiter=';')
        # LineID;PatternID;StopSeqCount;StopID;Direction
        # 101;1;0;169;1
        for row in r:
            if row[2] == "StopSeqCount" or len(row) < 5:
                continue
            
            lineId = row[0]
            
            patternId = int(row[1])
            seqCount = int(row[2])
            stopId = row[3]
            direction = row[4]
            
            # add to stopLines
            if stopId in stopLines:
                stopLines[stopId].append(lineId)
            else:
                stopLines[stopId] = [ lineId ]
            
            # collect directions
            if direction != "1" or patternId != 1:
                continue
            
            if lineId in workingLineStopsA:
                if workingLineStopsA[lineId]["seqCount"] < seqCount:
                    workingLineStopsA[lineId] = {
                        "stopId": stopId,
                        "seqCount": seqCount,
                    }
            else:
                workingLineStopsA[lineId] = {
                    "stopId": stopId,
                    "seqCount": seqCount,
                }
                
            if lineId in workingLineStopsB:
                if workingLineStopsB[lineId]["seqCount"] > seqCount:
                    workingLineStopsB[lineId] = {
                        "stopId": stopId,
                        "seqCount": seqCount,
                    }
            else:
                workingLineStopsB[lineId] = {
                    "stopId": stopId,
                    "seqCount": seqCount,
                }
                    
            
for line in workingLineStopsA:
    lineDirections[line] = {
        "1": workingLineStopsA[line]["stopId"],
        "2": workingLineStopsB[line]["stopId"],
    }

# result: each row has stopId, stopText, lineA, lineAName, lineADirectionId, lineADirectionText, lineB, lineBName, lineBDirectionId, lineBDirectionText, ...# group stops by diva, take one stopid
# stops: stopId -> stopText, diva
# divaStops: diva -> stopIds
# lines: lineId -> lineName
# lineDirections: line -> (direction1Id -> stopId), (direction2Id -> stopId)
# stopLines: stopId -> lines
for diva in divaStops:
    currentStops = divaStops[diva]
    allLines = []
    
    for stop in currentStops:
        if stop not in stopLines:
            continue
        
        allLines.extend(stopLines[stop])
    
    # remove duplicates
    allLines = list(set(allLines))
    
    # take one stop for diva, generate line
    representativeStop = currentStops[0]
    
    r = [representativeStop, stops[representativeStop][0]]
    
    for l in allLines:
        if l not in lines or l not in lineDirections:
            continue
        
        lineName = lines[l]
        directions = lineDirections[l]
        
        for d in directions:
            if directions[d] not in stops:
                continue
            
            dText = stops[directions[d]][0]
            r.extend([ l, lineName, d, dText.strip()])
    
    result.append(r)

result.sort(key=lambda x: x[1])

with open("clean-stops.csv", "w+", newline="") as outfile:
    w = csv.writer(outfile, delimiter=";")
    
    w.writerows(result)

# stopId -> diva lookup for the api proxy, which queries whole stations by diva
with open("../api-proxy/stop-divas.csv", "w+", newline="") as outfile:
    w = csv.writer(outfile, delimiter=";", lineterminator="\n")
    
    w.writerows(sorted(([stop, stops[stop][1]] for stop in stops), key=lambda x: int(x[0])))