#include "oeffi_types.h"

#include <ArduinoJson.h>
#include <algorithm>
#include <set>

namespace oeffi {

namespace {

std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(delim, start);
        if (pos == std::string::npos) {
            parts.push_back(s.substr(start));
            break;
        }
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

}  // namespace

std::vector<StopConfig> parseStopsQuery(const std::string& query) {
    std::vector<StopConfig> result;
    if (query.empty()) {
        return result;
    }

    for (const auto& token : split(query, ',')) {
        if (token.empty()) {
            continue;
        }
        auto plusPos = token.find('+');
        if (plusPos == std::string::npos || plusPos == 0) {
            continue;
        }

        StopConfig stop;
        stop.stopId = token.substr(0, plusPos);
        std::string dirPart = token.substr(plusPos + 1);

        if (!dirPart.empty()) {
            auto dashParts = split(dirPart, '-');
            for (size_t i = 0; i + 1 < dashParts.size(); i += 2) {
                if (!dashParts[i].empty() && !dashParts[i + 1].empty()) {
                    stop.directions.push_back({dashParts[i], dashParts[i + 1]});
                }
            }
        }
        result.push_back(std::move(stop));
    }

    return result;
}

std::string stopsToJson(const std::vector<StopConfig>& stops) {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& s : stops) {
        JsonObject obj = arr.add<JsonObject>();
        obj["stopId"] = s.stopId;
        JsonArray dirs = obj["directions"].to<JsonArray>();
        for (const auto& d : s.directions) {
            JsonObject dObj = dirs.add<JsonObject>();
            dObj["lineId"] = d.lineId;
            dObj["directionId"] = d.directionId;
        }
    }
    std::string out;
    serializeJson(doc, out);
    return out;
}

std::vector<StopConfig> stopsFromJson(const std::string& json) {
    std::vector<StopConfig> result;
    if (json.empty()) {
        return result;
    }
    JsonDocument doc;
    if (deserializeJson(doc, json) != DeserializationError::Ok) {
        return result;
    }

    JsonArrayConst arr = doc.is<JsonArrayConst>()
                             ? doc.as<JsonArrayConst>()
                             : doc["stops"].as<JsonArrayConst>();
    if (arr.isNull()) {
        return result;
    }

    for (JsonObjectConst obj : arr) {
        const char* stopId = obj["stopId"] | "";
        if (stopId[0] == '\0') {
            continue;
        }
        StopConfig s;
        s.stopId = stopId;
        JsonArrayConst dirs = obj["directions"].as<JsonArrayConst>();
        if (!dirs.isNull()) {
            for (JsonObjectConst dObj : dirs) {
                const char* lineId = dObj["lineId"] | "";
                const char* dirId = dObj["directionId"] | "";
                if (lineId[0] != '\0' && dirId[0] != '\0') {
                    s.directions.push_back({lineId, dirId});
                }
            }
        }
        result.push_back(std::move(s));
    }
    return result;
}

std::string buildWienerLinienUrl(const std::vector<StopConfig>& stops) {
    std::string url = "https://www.wienerlinien.at/ogd_realtime/monitor?";
    std::set<std::string> seen;
    bool first = true;
    for (const auto& s : stops) {
        if (s.stopId.empty() || !seen.insert(s.stopId).second) {
            continue;
        }
        if (!first) {
            url += "&";
        }
        url += "stopId=" + s.stopId;
        first = false;
    }
    if (!first) {
        url += "&";
    }
    url += "aArea=1";
    return url;
}

size_t utf8Length(const std::string& s) {
    size_t count = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

std::string utf8Truncate(const std::string& s, size_t maxChars) {
    size_t chars = 0;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t charLen = 1;
        if ((c & 0x80) == 0) {
            charLen = 1;
        } else if ((c & 0xE0) == 0xC0) {
            charLen = 2;
        } else if ((c & 0xF0) == 0xE0) {
            charLen = 3;
        } else if ((c & 0xF8) == 0xF0) {
            charLen = 4;
        }
        if (chars + 1 > maxChars || i + charLen > s.size()) {
            break;
        }
        i += charLen;
        ++chars;
    }
    return s.substr(0, i);
}

}  // namespace oeffi
