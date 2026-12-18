#include "wiener_linien_parser.h"

#include <map>

namespace oeffi {

namespace {

std::string variantToString(JsonVariantConst v) {
    if (v.isNull()) {
        return "";
    }
    if (v.is<const char*>()) {
        const char* s = v.as<const char*>();
        return s ? std::string(s) : "";
    }
    if (v.is<long>()) {
        return std::to_string(v.as<long>());
    }
    if (v.is<unsigned long>()) {
        return std::to_string(v.as<unsigned long>());
    }
    return v.as<std::string>();
}

}  // namespace

JsonDocument makeWienerLinienFilter() {
    JsonDocument filter;
    JsonObject monitor = filter["data"]["monitors"][0].to<JsonObject>();
    monitor["locationStop"]["properties"]["name"] = true;
    monitor["locationStop"]["properties"]["attributes"]["rbl"] = true;

    JsonObject line = monitor["lines"][0].to<JsonObject>();
    line["name"] = true;
    line["towards"] = true;
    line["direction"] = true;
    line["lineId"] = true;
    line["richtungsId"] = true;
    line["departures"]["departure"][0]["departureTime"]["countdown"] = true;
    return filter;
}

std::vector<Departure> extractDepartures(
    const JsonDocument& doc,
    const std::vector<StopConfig>& configuredStops,
    size_t maxDeparturesPerLine) {
    std::vector<Departure> result;

    JsonArrayConst monitors = doc["data"]["monitors"].as<JsonArrayConst>();
    if (monitors.isNull() || configuredStops.empty()) {
        return result;
    }

    // Map stopId -> pointer to StopConfig
    std::map<std::string, const StopConfig*> stopMap;
    for (const auto& stop : configuredStops) {
        if (!stop.stopId.empty()) {
            stopMap[stop.stopId] = &stop;
        }
    }

    // Pass 1: find DIVA ("locationStop.properties.name") for legacy stops
    // whose directions omit an explicit platform RBL.
    std::map<std::string, std::string> divaToStopId;
    for (JsonObjectConst m : monitors) {
        JsonObjectConst props = m["locationStop"]["properties"];
        std::string rbl = variantToString(props["attributes"]["rbl"]);
        if (stopMap.count(rbl) > 0) {
            std::string diva = variantToString(props["name"]);
            if (!diva.empty()) {
                divaToStopId[diva] = rbl;
            }
        }
    }

    // Pass 2: collect departures matching either exact (rbl, lineId, richtungsId)
    // or, for legacy filters without rbl, (diva, lineId, richtungsId).
    for (JsonObjectConst m : monitors) {
        JsonObjectConst props = m["locationStop"]["properties"];
        std::string mRbl = variantToString(props["attributes"]["rbl"]);
        std::string mDiva = variantToString(props["name"]);

        const StopConfig* legacyStop = nullptr;
        auto divaIt = divaToStopId.find(mDiva);
        if (divaIt != divaToStopId.end()) {
            auto stopIt = stopMap.find(divaIt->second);
            if (stopIt != stopMap.end()) {
                legacyStop = stopIt->second;
            }
        }

        JsonArrayConst lines = m["lines"].as<JsonArrayConst>();
        for (JsonObjectConst l : lines) {
            std::string lId = variantToString(l["lineId"]);
            std::string lDirId = variantToString(l["richtungsId"]);

            bool wanted = false;
            for (const auto& stop : configuredStops) {
                for (const auto& d : stop.directions) {
                    if (d.lineId != lId || d.directionId != lDirId) {
                        continue;
                    }
                    if (!d.rbl.empty()) {
                        if (d.rbl == mRbl) {
                            wanted = true;
                            break;
                        }
                    } else if (legacyStop == &stop) {
                        wanted = true;
                        break;
                    }
                }
                if (wanted) {
                    break;
                }
            }
            if (!wanted) {
                continue;
            }

            std::string lineName = variantToString(l["name"]);
            std::string towards = variantToString(l["towards"]);
            std::string trip = variantToString(l["direction"]);

            JsonArrayConst deps = l["departures"]["departure"].as<JsonArrayConst>();
            size_t count = 0;
            for (JsonObjectConst dep : deps) {
                if (count >= maxDeparturesPerLine) {
                    break;
                }
                JsonVariantConst cd = dep["departureTime"]["countdown"];
                if (cd.isNull()) {
                    continue;
                }
                Departure depItem;
                depItem.line = lineName;
                depItem.direction = towards;
                depItem.trip = trip;
                depItem.countdown = cd.as<int>();
                result.push_back(std::move(depItem));
                ++count;
            }
        }
    }

    return result;
}

bool parseWienerLinienJson(
    const std::string& rawJson,
    const std::vector<StopConfig>& configuredStops,
    std::vector<Departure>& outDepartures,
    size_t maxDeparturesPerLine) {
    JsonDocument filter = makeWienerLinienFilter();
    JsonDocument doc;
    DeserializationError err =
        deserializeJson(doc, rawJson, DeserializationOption::Filter(filter),
                        DeserializationOption::NestingLimit(WIENER_LINIEN_JSON_NESTING_LIMIT));
    if (err != DeserializationError::Ok) {
        return false;
    }
    outDepartures = extractDepartures(doc, configuredStops, maxDeparturesPerLine);
    return true;
}

}  // namespace oeffi
