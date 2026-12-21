#include "oeffi_types.h"

#include <ArduinoJson.h>
#include <algorithm>
#include <cctype>
#include <set>

namespace oeffi {

namespace {

bool isAllDigits(const std::string& s) {
    if (s.empty()) {
        return false;
    }
    for (unsigned char c : s) {
        if (!std::isdigit(c)) {
            return false;
        }
    }
    return true;
}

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
        // WebServer URL-decodes '+' in query strings into ' ', so accept both.
        auto sepPos = token.find_first_of("+ ");
        if (sepPos == std::string::npos || sepPos == 0) {
            continue;
        }

        std::string stopId = token.substr(0, sepPos);
        if (!isAllDigits(stopId)) {
            continue;
        }

        StopConfig stop;
        stop.stopId = std::move(stopId);
        std::string dirPart = token.substr(sepPos + 1);

        if (!dirPart.empty()) {
            auto dashParts = split(dirPart, '-');
            for (size_t i = 0; i + 1 < dashParts.size(); i += 2) {
                const std::string& lineId = dashParts[i];
                const std::string& dirSpec = dashParts[i + 1];
                std::string dirId = dirSpec;
                std::string rbl;
                auto rblSep = dirSpec.find('_');
                if (rblSep != std::string::npos) {
                    dirId = dirSpec.substr(0, rblSep);
                    rbl = dirSpec.substr(rblSep + 1);
                    if (!isAllDigits(rbl)) {
                        continue;
                    }
                }
                if (isAllDigits(lineId) && isAllDigits(dirId)) {
                    stop.directions.push_back({lineId, dirId, std::move(rbl)});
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
            if (!d.rbl.empty()) {
                dObj["rbl"] = d.rbl;
            }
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
        std::string stopId = obj["stopId"] | "";
        if (!isAllDigits(stopId)) {
            continue;
        }
        StopConfig s;
        s.stopId = std::move(stopId);
        JsonArrayConst dirs = obj["directions"].as<JsonArrayConst>();
        if (!dirs.isNull()) {
            for (JsonObjectConst dObj : dirs) {
                std::string lineId = dObj["lineId"] | "";
                std::string dirId = dObj["directionId"] | "";
                std::string rbl = dObj["rbl"] | "";
                if (!rbl.empty() && !isAllDigits(rbl)) {
                    rbl.clear();
                }
                if (isAllDigits(lineId) && isAllDigits(dirId)) {
                    s.directions.push_back(
                        {std::move(lineId), std::move(dirId), std::move(rbl)});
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
    bool needArea = false;

    auto appendStopId = [&](const std::string& id) {
        if (id.empty() || !seen.insert(id).second) {
            return;
        }
        if (!first) {
            url += "&";
        }
        url += "stopId=" + id;
        first = false;
    };

    for (const auto& s : stops) {
        bool hasLegacyDir = s.directions.empty();
        for (const auto& d : s.directions) {
            if (!d.rbl.empty()) {
                appendStopId(d.rbl);
            } else {
                hasLegacyDir = true;
            }
        }
        if (hasLegacyDir) {
            appendStopId(s.stopId);
            needArea = true;
        }
    }
    if (needArea) {
        if (!first) {
            url += "&";
        }
        url += "aArea=1";
    }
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
