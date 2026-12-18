from collections import Counter
import csv

# result: each row has stopId, stopText, followed by 5-tuples:
#   lineId, lineName, directionId, directionName, rbl
# Stops are grouped by DIVA so each station appears once in the UI while every
# (line, direction) keeps its exact platform RBL and reachable destination.

stop_names = {}  # stopId (rbl) -> stopText (includes termini without a DIVA)
stops = {}       # stopId (rbl) -> (stopText, diva)
diva_stops = {}  # diva -> [stopId, ...]
lines = {}       # lineId -> lineName
patterns = {}    # (lineId, patternId, direction) -> [(seqCount, stopId), ...]

with open("wienerlinien-ogd-haltepunkte.csv", newline="", encoding="utf-8") as csvfile:
    for row in csv.reader(csvfile, delimiter=";"):
        if len(row) < 3:
            continue
        stop, diva, stop_text = row[0].strip(), row[1].strip(), row[2].strip()
        if not stop or not stop_text or stop_text == "StopText":
            continue
        stop_names[stop] = stop_text
        if not diva:
            continue
        stops[stop] = (stop_text, diva)
        diva_stops.setdefault(diva, []).append(stop)

with open("wienerlinien-ogd-linien.csv", newline="", encoding="utf-8") as csvfile:
    for row in csv.reader(csvfile, delimiter=";"):
        if len(row) < 2 or row[0] == "LineID":
            continue
        lines[row[0].strip()] = row[1].strip()

with open("wienerlinien-ogd-fahrwegverlaeufe.csv", newline="", encoding="utf-8") as csvfile:
    for row in csv.reader(csvfile, delimiter=";"):
        if len(row) < 5 or row[2] == "StopSeqCount":
            continue
        line_id = row[0].strip()
        pattern_id = int(row[1])
        seq_count = int(row[2])
        stop_id = row[3].strip()
        direction = row[4].strip()
        if direction not in ("1", "2"):
            continue
        patterns.setdefault((line_id, pattern_id, direction), []).append((seq_count, stop_id))

# Main terminus per (lineId, direction) taken from the lowest patternId.
main_terminus = {}
for (line_id, pattern_id, direction), seqs in sorted(patterns.items()):
    if (line_id, direction) in main_terminus:
        continue
    seqs.sort()
    end_stop = seqs[-1][1]
    if end_stop in stop_names:
        main_terminus[(line_id, direction)] = stop_names[end_stop]

# Collect reachable termini per (rbl, lineId, direction), skipping the final
# stop of each pattern where passengers only alight.
by_rbl = {}  # rbl -> {(lineId, direction): Counter(terminus_name)}
for (line_id, pattern_id, direction), seqs in patterns.items():
    seqs.sort()
    stop_ids = [s for _, s in seqs]
    end_stop = stop_ids[-1]
    if end_stop not in stop_names:
        continue
    end_name = stop_names[end_stop]
    for rbl in stop_ids[:-1]:
        if rbl in stops:
            by_rbl.setdefault(rbl, {}).setdefault((line_id, direction), Counter())[end_name] += 1

result = []
for diva in sorted(diva_stops.keys()):
    current_stops = diva_stops[diva]
    representative_stop = current_stops[0]

    entries = []
    for rbl in current_stops:
        for (line_id, direction), counts in by_rbl.get(rbl, {}).items():
            if line_id not in lines:
                continue
            main_end = main_terminus.get((line_id, direction))
            if main_end and main_end in counts:
                direction_text = main_end
            else:
                direction_text = sorted(counts.items(), key=lambda x: (-x[1], x[0]))[0][0]
            entries.append((lines[line_id], direction_text, int(rbl), line_id, direction, rbl))

    entries.sort()
    row_out = [representative_stop, stops[representative_stop][0]]
    for line_name, direction_text, _, line_id, direction, rbl in entries:
        row_out.extend([line_id, line_name, direction, direction_text, rbl])

    result.append(row_out)

result.sort(key=lambda x: (x[1], x[0]))

with open("clean-stops.csv", "w", newline="", encoding="utf-8") as outfile:
    csv.writer(outfile, delimiter=";").writerows(result)
