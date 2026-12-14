#include "persistence.h"

#include <Preferences.h>

namespace persistence {

namespace {
constexpr const char* NVS_NAMESPACE = "oeffi";
constexpr const char* KEY_STOPS = "stops";
constexpr const char* KEY_WIFI_SSID = "wifi_ssid";
constexpr const char* KEY_WIFI_PASS = "wifi_pass";
}  // namespace

std::string loadStopsJson() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return "[]";
    }
    String raw = prefs.getString(KEY_STOPS, "[]");
    prefs.end();
    if (raw.isEmpty()) {
        return "[]";
    }
    return std::string(raw.c_str());
}

std::vector<oeffi::StopConfig> loadStops() {
    return oeffi::stopsFromJson(loadStopsJson());
}

void saveStops(const std::vector<oeffi::StopConfig>& stops) {
    std::string json = oeffi::stopsToJson(stops);
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putString(KEY_STOPS, json.c_str());
    prefs.end();
}

bool loadWifiCredentials(String& outSsid, String& outPassword) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return false;
    }
    outSsid = prefs.getString(KEY_WIFI_SSID, "");
    outPassword = prefs.getString(KEY_WIFI_PASS, "");
    prefs.end();
    return !outSsid.isEmpty();
}

void saveWifiCredentials(const String& ssid, const String& password) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putString(KEY_WIFI_SSID, ssid);
    prefs.putString(KEY_WIFI_PASS, password);
    prefs.end();
}

}  // namespace persistence
