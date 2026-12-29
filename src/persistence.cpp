#include "persistence.h"

#include <Preferences.h>
#include <esp_system.h>

#include "config.h"

namespace persistence {

namespace {
constexpr const char* NVS_NAMESPACE = "oeffi";
constexpr const char* KEY_STOPS = "stops";
constexpr const char* KEY_WIFI_SSID = "wifi_ssid";
constexpr const char* KEY_WIFI_PASS = "wifi_pass";
constexpr const char* KEY_DISPLAY_MODE = "disp_mode";
constexpr const char* KEY_DISPLAY_ROTATION = "disp_rot";
constexpr const char* KEY_QUIET_START = "qt_start";
constexpr const char* KEY_QUIET_END = "qt_end";
constexpr const char* KEY_QUIET_INTERVAL = "qt_int";
constexpr const char* KEY_FINE_REFRESH = "fine_ref";
constexpr const char* KEY_ADMIN_AUTH_EN = "auth_en";
constexpr const char* KEY_ADMIN_AUTH_PW = "auth_pw";
constexpr const char* KEY_DEVICE_UUID = "dev_uuid";
constexpr const char* KEY_DEVICE_SECRET = "dev_sec";
constexpr const char* KEY_CONFIG_DIRTY = "cfg_dirty";
constexpr const char* KEY_REMOTE_SYNC_EN = "rem_sync";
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

bool saveStops(const std::vector<oeffi::StopConfig>& stops) {
    std::string json = oeffi::stopsToJson(stops);
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return false;
    }
    size_t written = prefs.putString(KEY_STOPS, json.c_str());
    prefs.end();
    return written == json.size();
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

uint8_t loadDisplayRotation() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return DEFAULT_DISPLAY_ROTATION;
    }
    uint8_t rot = prefs.getUChar(KEY_DISPLAY_ROTATION, DEFAULT_DISPLAY_ROTATION);
    prefs.end();
    return rot <= 3 ? rot : DEFAULT_DISPLAY_ROTATION;
}

void saveDisplayRotation(uint8_t rotation) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putUChar(KEY_DISPLAY_ROTATION, rotation & 3);
    prefs.end();
}

oeffi::QuietTime loadQuietTime() {
    oeffi::QuietTime q;
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return q;
    }
    q.startMin = prefs.getInt(KEY_QUIET_START, QUIET_START_DEFAULT_MIN);
    q.endMin = prefs.getInt(KEY_QUIET_END, QUIET_END_DEFAULT_MIN);
    q.intervalMin = prefs.getInt(KEY_QUIET_INTERVAL, QUIET_INTERVAL_DEFAULT_MIN);
    prefs.end();
    return q;
}

void saveQuietTime(const oeffi::QuietTime& quiet) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putInt(KEY_QUIET_START, quiet.startMin);
    prefs.putInt(KEY_QUIET_END, quiet.endMin);
    prefs.putInt(KEY_QUIET_INTERVAL, quiet.intervalMin);
    prefs.end();
}

int loadFineRefreshSec() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return FINE_REFRESH_DEFAULT_SEC;
    }
    int v = prefs.getInt(KEY_FINE_REFRESH, FINE_REFRESH_DEFAULT_SEC);
    prefs.end();
    if (v < FINE_REFRESH_MIN_SEC) return FINE_REFRESH_MIN_SEC;
    if (v > FINE_REFRESH_MAX_SEC) return FINE_REFRESH_MAX_SEC;
    return v;
}

void saveFineRefreshSec(int seconds) {
    if (seconds < FINE_REFRESH_MIN_SEC) seconds = FINE_REFRESH_MIN_SEC;
    if (seconds > FINE_REFRESH_MAX_SEC) seconds = FINE_REFRESH_MAX_SEC;
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putInt(KEY_FINE_REFRESH, seconds);
    prefs.end();
}

bool loadAdminAuth(bool& outEnabled, String& outPassword) {
    outEnabled = false;
    outPassword = "";
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return false;
    }
    outEnabled = prefs.getBool(KEY_ADMIN_AUTH_EN, false);
    outPassword = prefs.getString(KEY_ADMIN_AUTH_PW, "");
    prefs.end();
    if (outPassword.isEmpty()) {
        outEnabled = false;
    }
    return outEnabled;
}

void saveAdminAuth(bool enabled, const String& password) {
    if (password.isEmpty()) {
        enabled = false;
    }
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putBool(KEY_ADMIN_AUTH_EN, enabled);
    prefs.putString(KEY_ADMIN_AUTH_PW, password);
    prefs.end();
}

std::string loadOrCreateDeviceUuid() {
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, true)) {
        String existing = prefs.getString(KEY_DEVICE_UUID, "");
        prefs.end();
        std::string s(existing.c_str());
        if (oeffi::isValidUuid(s)) {
            return s;
        }
    }

    uint8_t raw[16];
    esp_fill_random(raw, sizeof(raw));
    std::string uuid = oeffi::formatUuidV4(raw);

    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.putString(KEY_DEVICE_UUID, uuid.c_str());
        prefs.end();
    }
    return uuid;
}

std::string loadOrCreateDeviceSecret() {
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, true)) {
        String existing = prefs.getString(KEY_DEVICE_SECRET, "");
        prefs.end();
        if (existing.length() == 64) {
            return std::string(existing.c_str());
        }
    }

    uint8_t raw[32];
    esp_fill_random(raw, sizeof(raw));
    std::string secret = oeffi::formatHexBytes(raw, sizeof(raw));

    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.putString(KEY_DEVICE_SECRET, secret.c_str());
        prefs.end();
    }
    return secret;
}

bool isConfigDirty() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return false;
    }
    bool dirty = prefs.getBool(KEY_CONFIG_DIRTY, false);
    prefs.end();
    return dirty;
}

void setConfigDirty(bool dirty) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    if (prefs.getBool(KEY_CONFIG_DIRTY, false) != dirty) {
        prefs.putBool(KEY_CONFIG_DIRTY, dirty);
    }
    prefs.end();
}

bool loadRemoteSyncEnabled() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return true;
    }
    bool enabled = prefs.getBool(KEY_REMOTE_SYNC_EN, true);
    prefs.end();
    return enabled;
}

void saveRemoteSyncEnabled(bool enabled) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putBool(KEY_REMOTE_SYNC_EN, enabled);
    prefs.end();
}

oeffi::RemoteConfig loadRemoteConfig() {
    oeffi::RemoteConfig cfg;
    cfg.stops = loadStops();
    cfg.displayMode = loadDisplayMode();
    cfg.displayRotation = loadDisplayRotation();
    cfg.quietTime = loadQuietTime();
    cfg.fineRefreshSec = loadFineRefreshSec();
    return cfg;
}

bool saveRemoteConfig(const oeffi::RemoteConfig& cfg) {
    if (!saveStops(cfg.stops)) {
        return false;
    }
    saveDisplayMode(cfg.displayMode);
    saveDisplayRotation(cfg.displayRotation);
    saveQuietTime(cfg.quietTime);
    saveFineRefreshSec(cfg.fineRefreshSec);
    return true;
}

}  // namespace persistence
