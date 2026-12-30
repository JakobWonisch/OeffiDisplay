#include "oeffi_types.h"

namespace oeffi {

bool isQuietTime(int minutesOfDay, int startMin, int endMin) {
    if (minutesOfDay < 0 || startMin == endMin) {
        return false;
    }
    if (startMin < endMin) {
        return minutesOfDay >= startMin && minutesOfDay < endMin;
    }
    return minutesOfDay >= startMin || minutesOfDay < endMin;
}

bool isDailyOtaDue(int localDayKey, int minutesOfDay, int targetMin,
                   int lastCheckedDayKey) {
    if (localDayKey < 0 || minutesOfDay < 0) {
        return false;
    }
    return minutesOfDay >= targetMin && localDayKey != lastCheckedDayKey;
}

int selectRefreshIntervalSec(const std::vector<Departure>& departures,
                             int coarseIntervalSec,
                             int fineIntervalSec,
                             int thresholdMin) {
    for (const auto& d : departures) {
        if (d.countdown <= thresholdMin) {
            return fineIntervalSec;
        }
    }
    return coarseIntervalSec;
}

std::string deriveBeaconUrl(const std::string& homebaseUrl) {
    std::string url = homebaseUrl;
    while (!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    if (url.empty()) {
        return "";
    }
    const std::string v1Beacon = "/v1/beacon";
    if (url.size() >= v1Beacon.size() &&
        url.compare(url.size() - v1Beacon.size(), v1Beacon.size(), v1Beacon) == 0) {
        return url;
    }
    const std::string bareBeacon = "/beacon";
    if (url.size() >= bareBeacon.size() &&
        url.compare(url.size() - bareBeacon.size(), bareBeacon.size(), bareBeacon) == 0) {
        return url;
    }
    const std::string v1Hb = "/v1/heartbeat";
    if (url.size() >= v1Hb.size() &&
        url.compare(url.size() - v1Hb.size(), v1Hb.size(), v1Hb) == 0) {
        return url.substr(0, url.size() - v1Hb.size()) + "/v1/beacon";
    }
    return url + "/v1/beacon";
}

std::string deriveHeartbeatUrl(const std::string& homebaseUrl) {
    std::string url = homebaseUrl;
    while (!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    if (url.empty()) {
        return "";
    }
    const std::string v1Hb = "/v1/heartbeat";
    if (url.size() >= v1Hb.size() &&
        url.compare(url.size() - v1Hb.size(), v1Hb.size(), v1Hb) == 0) {
        return url;
    }
    const std::string v1Beacon = "/v1/beacon";
    if (url.size() >= v1Beacon.size() &&
        url.compare(url.size() - v1Beacon.size(), v1Beacon.size(), v1Beacon) == 0) {
        return url.substr(0, url.size() - v1Beacon.size()) + "/v1/heartbeat";
    }
    const std::string bareBeacon = "/beacon";
    if (url.size() >= bareBeacon.size() &&
        url.compare(url.size() - bareBeacon.size(), bareBeacon.size(), bareBeacon) == 0) {
        return url.substr(0, url.size() - bareBeacon.size()) + "/heartbeat";
    }
    return url + "/v1/heartbeat";
}

}  // namespace oeffi
