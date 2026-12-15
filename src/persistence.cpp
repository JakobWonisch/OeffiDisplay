#include "persistence.h"

#include <Preferences.h>

namespace persistence {

namespace {
constexpr const char* NVS_NAMESPACE = "oeffi";
constexpr const char* KEY_STOPS = "stops";
constexpr const char* KEY_WIFI_SSID = "wifi_ssid";
constexpr const char* KEY_WIFI_PASS = "wifi_pass";
constexpr const char* KEY_DISPLAY_MODE = "disp_mode";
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

oeffi::DisplayMode loadDisplayMode() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return oeffi::DisplayMode::TwoLines;
    }
    String raw = prefs.getString(KEY_DISPLAY_MODE, "");
    prefs.end();
    // Unknown or missing values fall back to the default two-lines mode.
    return oeffi::displayModeFromString(std::string(raw.c_str()));
}

void saveDisplayMode(oeffi::DisplayMode mode) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putString(KEY_DISPLAY_MODE, oeffi::displayModeToString(mode).c_str());
    prefs.end();
}

}  // namespace persistence
