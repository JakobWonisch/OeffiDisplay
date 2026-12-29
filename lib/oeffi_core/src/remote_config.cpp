#include "remote_config.h"

#include <ArduinoJson.h>
#include <cctype>
#include <cstdio>

namespace oeffi {

namespace {

bool isAllDigitsStr(const std::string& s) {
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

int clampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

}  // namespace

bool operator==(const DirectionFilter& a, const DirectionFilter& b) {
    return a.lineId == b.lineId && a.directionId == b.directionId && a.rbl == b.rbl;
}

bool operator!=(const DirectionFilter& a, const DirectionFilter& b) {
    return !(a == b);
}

bool operator==(const StopConfig& a, const StopConfig& b) {
    return a.stopId == b.stopId && a.directions == b.directions;
}

bool operator!=(const StopConfig& a, const StopConfig& b) {
    return !(a == b);
}

bool operator==(const QuietTime& a, const QuietTime& b) {
    return a.startMin == b.startMin && a.endMin == b.endMin &&
           a.intervalMin == b.intervalMin;
}

bool operator!=(const QuietTime& a, const QuietTime& b) {
    return !(a == b);
}

bool operator==(const RemoteConfig& a, const RemoteConfig& b) {
    return a.stops == b.stops && a.displayMode == b.displayMode &&
           (a.displayRotation & 3) == (b.displayRotation & 3) &&
           a.quietTime == b.quietTime && a.fineRefreshSec == b.fineRefreshSec;
}

bool operator!=(const RemoteConfig& a, const RemoteConfig& b) {
    return !(a == b);
}

std::string remoteConfigToJson(const RemoteConfig& cfg) {
    JsonDocument doc;
    JsonArray stopsArr = doc["stops"].to<JsonArray>();
    for (const auto& s : cfg.stops) {
        JsonObject obj = stopsArr.add<JsonObject>();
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
    doc["displayMode"] = displayModeToString(cfg.displayMode);
    doc["displayRotation"] = static_cast<unsigned>(cfg.displayRotation & 3);
    JsonObject qt = doc["quietTime"].to<JsonObject>();
    qt["startMin"] = clampInt(cfg.quietTime.startMin, 0, 1439);
    qt["endMin"] = clampInt(cfg.quietTime.endMin, 0, 1439);
    qt["intervalMin"] = clampInt(cfg.quietTime.intervalMin, 1, 240);
    doc["fineRefreshSec"] = clampInt(cfg.fineRefreshSec, 5, 60);

    std::string out;
    serializeJson(doc, out);
    return out;
}

bool remoteConfigFromJson(const std::string& json,
                          RemoteConfig& out,
                          const RemoteConfig& defaults) {
    if (json.empty()) {
        return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, json) != DeserializationError::Ok) {
        return false;
    }
    if (!doc.is<JsonObjectConst>()) {
        return false;
    }

    out = defaults;

    if (doc["stops"].is<JsonArrayConst>()) {
        out.stops.clear();
        for (JsonObjectConst obj : doc["stops"].as<JsonArrayConst>()) {
            std::string stopId = obj["stopId"] | "";
            if (!isAllDigitsStr(stopId)) {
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
                    if (!rbl.empty() && !isAllDigitsStr(rbl)) {
                        rbl.clear();
                    }
                    if (isAllDigitsStr(lineId) && isAllDigitsStr(dirId)) {
                        s.directions.push_back(
                            {std::move(lineId), std::move(dirId), std::move(rbl)});
                    }
                }
            }
            out.stops.push_back(std::move(s));
        }
    }

    if (doc["displayMode"].is<const char*>()) {
        out.displayMode = displayModeFromString(doc["displayMode"].as<const char*>());
    }

    if (doc["displayRotation"].is<int>()) {
        int rot = doc["displayRotation"].as<int>();
        if (rot >= 0 && rot <= 3) {
            out.displayRotation = static_cast<uint8_t>(rot);
        }
    } else if (doc["displayRotation"].is<const char*>()) {
        out.displayRotation =
            parseDisplayRotation(doc["displayRotation"].as<const char*>(), defaults.displayRotation);
    }

    if (doc["quietTime"].is<JsonObjectConst>()) {
        JsonObjectConst qt = doc["quietTime"].as<JsonObjectConst>();
        if (qt["startMin"].is<int>()) {
            out.quietTime.startMin = clampInt(qt["startMin"].as<int>(), 0, 1439);
        }
        if (qt["endMin"].is<int>()) {
            out.quietTime.endMin = clampInt(qt["endMin"].as<int>(), 0, 1439);
        }
        if (qt["intervalMin"].is<int>()) {
            out.quietTime.intervalMin = clampInt(qt["intervalMin"].as<int>(), 1, 240);
        }
    }

    if (doc["fineRefreshSec"].is<int>()) {
        out.fineRefreshSec = clampInt(doc["fineRefreshSec"].as<int>(), 5, 60);
    }

    return true;
}

std::string formatUuidV4(const uint8_t bytes[16]) {
    uint8_t b[16];
    for (size_t i = 0; i < 16; ++i) {
        b[i] = bytes[i];
    }
    b[6] = static_cast<uint8_t>((b[6] & 0x0F) | 0x40);  // version 4
    b[8] = static_cast<uint8_t>((b[8] & 0x3F) | 0x80);  // RFC 4122 variant

    char buf[37];
    std::snprintf(
        buf, sizeof(buf),
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10],
        b[11], b[12], b[13], b[14], b[15]);
    return std::string(buf);
}

std::string formatHexBytes(const uint8_t* bytes, size_t len) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHexDigits[(bytes[i] >> 4) & 0x0F]);
        out.push_back(kHexDigits[bytes[i] & 0x0F]);
    }
    return out;
}

bool isValidUuid(const std::string& uuid) {
    if (uuid.size() != 36) {
        return false;
    }
    for (size_t i = 0; i < 36; ++i) {
        char c = uuid[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
                return false;
            }
        }
    }
    return true;
}

std::string deriveConfigApiUrl(const std::string& beaconUrl,
                               const std::string& deviceUuid) {
    if (beaconUrl.empty() || !isValidUuid(deviceUuid)) {
        return "";
    }
    auto schemeEnd = beaconUrl.find("://");
    if (schemeEnd == std::string::npos) {
        return "";
    }
    std::string base = beaconUrl;
    // Strip trailing "/v1/beacon" if present; otherwise preserve any base path prefix.
    const std::string suffix = "/v1/beacon";
    if (base.size() >= suffix.size() &&
        base.compare(base.size() - suffix.size(), suffix.size(), suffix) == 0) {
        base.erase(base.size() - suffix.size());
    } else {
        while (!base.empty() && base.back() == '/') {
            base.pop_back();
        }
    }
    return base + "/v1/config?device=" + deviceUuid;
}

uint32_t configSyncBackoffSec(uint32_t attempt) {
    static constexpr uint32_t kDelays[] = {15, 30, 60, 120, 300, 600, 1800};
    constexpr size_t kCount = sizeof(kDelays) / sizeof(kDelays[0]);
    if (attempt >= kCount) {
        return kDelays[kCount - 1];
    }
    return kDelays[attempt];
}

ConfigSyncDecision decideConfigSync(bool localDirty,
                                    const RemoteConfig& localCfg,
                                    ServerConfigFetchStatus status,
                                    const RemoteConfig* serverCfg) {
    if (localDirty) {
        if (status == ServerConfigFetchStatus::Ok && serverCfg != nullptr &&
            *serverCfg == localCfg) {
            return ConfigSyncDecision::ClearDirty;
        }
        return ConfigSyncDecision::RetryUploadWithBackoff;
    }

    if (status == ServerConfigFetchStatus::NotFound) {
        return ConfigSyncDecision::UploadLocalConfig;
    }
    if (status == ServerConfigFetchStatus::Ok && serverCfg != nullptr) {
        if (*serverCfg != localCfg) {
            return ConfigSyncDecision::ApplyServerConfig;
        }
    }
    return ConfigSyncDecision::NoOp;
}

}  // namespace oeffi
