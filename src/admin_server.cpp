#include "admin_server.h"

#include <ArduinoJson.h>

#include "config.h"
#include "generated_assets.h"
#include "oeffi_types.h"
#include "persistence.h"

AdminServer::AdminServer() : server_(WEBSERVER_PORT) {}

namespace {

// Parses "HH:MM" into minutes since midnight; returns fallback on malformed input.
int parseHm(const String& hm, int fallback) {
    int colon = hm.indexOf(':');
    if (colon <= 0) {
        return fallback;
    }
    int h = hm.substring(0, colon).toInt();
    int m = hm.substring(colon + 1).toInt();
    if (h < 0 || h > 23 || m < 0 || m > 59) {
        return fallback;
    }
    return h * 60 + m;
}

}  // namespace

void AdminServer::begin(OtaTriggerCallback onOtaCheck,
                        RotationChangeCallback onRotationChange,
                        ConfigChangeCallback onConfigChange,
                        RemotePushCallback onRemotePush,
                        RemotePullCallback onRemotePull) {
    onOtaCheck_ = std::move(onOtaCheck);
    onRotationChange_ = std::move(onRotationChange);
    onConfigChange_ = std::move(onConfigChange);
    onRemotePush_ = std::move(onRemotePush);
    onRemotePull_ = std::move(onRemotePull);

    server_.on("/", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/", HTTP_POST, [this]() { handleRoot(); });
    server_.on("/stops", HTTP_GET, [this]() { handleStops(); });
    server_.on("/start", HTTP_GET, [this]() { handleStart(); });
    server_.on("/quiet", HTTP_GET, [this]() { handleQuiet(); });
    server_.on("/refresh", HTTP_GET, [this]() { handleRefresh(); });
    server_.on("/rotation", HTTP_GET, [this]() { handleRotation(); });
    server_.on("/auth", HTTP_GET, [this]() { handleAuth(); });
    server_.on("/ota/status", HTTP_GET, [this]() { handleOtaStatus(); });
    server_.on("/ota/check", HTTP_POST, [this]() { handleOtaCheck(); });
    server_.on("/remote/push", HTTP_POST, [this]() { handleRemotePush(); });
    server_.on("/remote/pull", HTTP_POST, [this]() { handleRemotePull(); });
    server_.onNotFound([this]() { handleRoot(); });

    server_.begin();
    Serial.printf("[http] Admin server listening on port %u\n", WEBSERVER_PORT);
}

void AdminServer::handleClient() {
    server_.handleClient();
}

bool AdminServer::requireAuth() {
    bool enabled = false;
    String password;
    if (!persistence::loadAdminAuth(enabled, password)) {
        return true;
    }
    if (server_.authenticate("admin", password.c_str()) ||
        server_.authenticate("", password.c_str())) {
        return true;
    }
    server_.requestAuthentication(BASIC_AUTH, "Oeffi Display Admin");
    return false;
}

void AdminServer::handleRoot() {
    clientSeen_ = true;
    if (!requireAuth()) {
        return;
    }

    bool syncedConfigChanged = false;

    if (server_.hasArg("stops")) {
        String stopsArg = server_.arg("stops");
        auto parsed = oeffi::parseStopsQuery(std::string(stopsArg.c_str()));
        persistence::saveStops(parsed);
        syncedConfigChanged = true;
        Serial.printf("[http] Saved %u stops\n", static_cast<unsigned>(parsed.size()));
    }

    if (server_.hasArg("wifiName") && server_.hasArg("wifiPassword")) {
        String ssid = server_.arg("wifiName");
        String pass = server_.arg("wifiPassword");
        if (!ssid.isEmpty()) {
            persistence::saveWifiCredentials(ssid, pass);
            Serial.printf("[http] Saved Wi-Fi credentials for '%s'\n", ssid.c_str());
        }
    }

    if (server_.hasArg("displayMode")) {
        auto displayMode =
            oeffi::displayModeFromString(std::string(server_.arg("displayMode").c_str()));
        persistence::saveDisplayMode(displayMode);
        syncedConfigChanged = true;
        Serial.printf("[http] Saved display mode '%s'\n",
                      oeffi::displayModeToString(displayMode).c_str());
    }

    if (server_.hasArg("displayRotation")) {
        uint8_t fallback = persistence::loadDisplayRotation();
        uint8_t rotation = oeffi::parseDisplayRotation(
            std::string(server_.arg("displayRotation").c_str()), fallback);
        persistence::saveDisplayRotation(rotation);
        syncedConfigChanged = true;
        Serial.printf("[http] Saved display rotation %u (%u deg)\n",
                      static_cast<unsigned>(rotation),
                      static_cast<unsigned>(rotation) * 90U);
        if (onRotationChange_) {
            onRotationChange_(rotation);
        }
    }

    if (server_.hasArg("quietStart") || server_.hasArg("quietEnd") ||
        server_.hasArg("quietInterval")) {
        oeffi::QuietTime q = persistence::loadQuietTime();
        if (server_.hasArg("quietStart")) {
            q.startMin = parseHm(server_.arg("quietStart"), q.startMin);
        }
        if (server_.hasArg("quietEnd")) {
            q.endMin = parseHm(server_.arg("quietEnd"), q.endMin);
        }
        if (server_.hasArg("quietInterval")) {
            int v = server_.arg("quietInterval").toInt();
            if (v >= 1 && v <= 240) {
                q.intervalMin = v;
            }
        }
        persistence::saveQuietTime(q);
        syncedConfigChanged = true;
        Serial.printf("[http] Saved quiet time %02d:%02d-%02d:%02d every %d min\n",
                      q.startMin / 60, q.startMin % 60, q.endMin / 60, q.endMin % 60,
                      q.intervalMin);
    }

    if (server_.hasArg("fineRefreshInterval")) {
        int v = server_.arg("fineRefreshInterval").toInt();
        if (v >= FINE_REFRESH_MIN_SEC && v <= FINE_REFRESH_MAX_SEC) {
            persistence::saveFineRefreshSec(v);
            syncedConfigChanged = true;
            Serial.printf("[http] Saved fine refresh interval %d s\n", v);
        }
    }

    if (syncedConfigChanged) {
        persistence::setConfigDirty(true);
        if (onConfigChange_) {
            onConfigChange_();
        }
    }

    if (server_.method() == HTTP_POST && server_.hasArg("remoteSyncSubmitted")) {
        bool wantEnabled = server_.hasArg("remoteSyncEnabled") &&
                           server_.arg("remoteSyncEnabled") == "1";
        persistence::saveRemoteSyncEnabled(wantEnabled);
        Serial.printf("[http] Saved remote sync (enabled=%d)\n", wantEnabled ? 1 : 0);
        if (wantEnabled && onConfigChange_) {
            onConfigChange_();
        }
    }

    if (server_.method() == HTTP_POST && server_.hasArg("adminAuthSubmitted")) {
        bool existingEnabled = false;
        String existingPass;
        persistence::loadAdminAuth(existingEnabled, existingPass);
        bool wantEnabled = server_.hasArg("adminAuthEnabled") &&
                           server_.arg("adminAuthEnabled") == "1";
        String newPass = server_.hasArg("adminPassword") ? server_.arg("adminPassword") : "";
        String effectivePass = newPass.isEmpty() ? existingPass : newPass;
        bool effectiveEnabled = wantEnabled && !effectivePass.isEmpty();
        persistence::saveAdminAuth(effectiveEnabled, effectivePass);
        Serial.printf("[http] Saved admin auth (enabled=%d)\n", effectiveEnabled ? 1 : 0);
    }

    std::string stopsJson = persistence::loadStopsJson();
    std::string displayMode = oeffi::displayModeToString(persistence::loadDisplayMode());
    size_t totalLen = ASSET_ADMIN_HTML_PREFIX_LEN + stopsJson.size() +
                      ASSET_ADMIN_HTML_MID_LEN + displayMode.size() +
                      ASSET_ADMIN_HTML_SUFFIX_LEN;

    server_.setContentLength(totalLen);
    server_.send(200, "text/html; charset=utf-8", "");
    server_.sendContent_P(reinterpret_cast<const char*>(ASSET_ADMIN_HTML_PREFIX),
                          ASSET_ADMIN_HTML_PREFIX_LEN);
    server_.sendContent(stopsJson.c_str(), stopsJson.size());
    server_.sendContent_P(reinterpret_cast<const char*>(ASSET_ADMIN_HTML_MID),
                          ASSET_ADMIN_HTML_MID_LEN);
    server_.sendContent(displayMode.c_str(), displayMode.size());
    server_.sendContent_P(reinterpret_cast<const char*>(ASSET_ADMIN_HTML_SUFFIX),
                          ASSET_ADMIN_HTML_SUFFIX_LEN);
}

void AdminServer::handleStops() {
    clientSeen_ = true;
    if (!requireAuth()) {
        return;
    }
    server_.sendHeader("Content-Encoding", "gzip");
    server_.sendHeader("Cache-Control", "max-age=3600");
    server_.send_P(200, "application/json; charset=utf-8",
                   reinterpret_cast<const char*>(ASSET_STOPS_JSON_GZ),
                   ASSET_STOPS_JSON_GZ_LEN);
}

void AdminServer::handleStart() {
    clientSeen_ = true;
    if (!requireAuth()) {
        return;
    }
    server_.sendHeader("Content-Encoding", "gzip");
    server_.send_P(200, "text/html; charset=utf-8",
                   reinterpret_cast<const char*>(ASSET_STARTUP_HTML_GZ),
                   ASSET_STARTUP_HTML_GZ_LEN);
    startRequested_ = true;
}

void AdminServer::handleQuiet() {
    if (!requireAuth()) {
        return;
    }
    auto q = persistence::loadQuietTime();
    char start[6];
    char end[6];
    snprintf(start, sizeof(start), "%02d:%02d", q.startMin / 60, q.startMin % 60);
    snprintf(end, sizeof(end), "%02d:%02d", q.endMin / 60, q.endMin % 60);
    JsonDocument doc;
    doc["start"] = start;
    doc["end"] = end;
    doc["interval"] = q.intervalMin;
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleRefresh() {
    if (!requireAuth()) {
        return;
    }
    JsonDocument doc;
    doc["fineInterval"] = persistence::loadFineRefreshSec();
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleRotation() {
    if (!requireAuth()) {
        return;
    }
    JsonDocument doc;
    doc["rotation"] = persistence::loadDisplayRotation();
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleAuth() {
    if (!requireAuth()) {
        return;
    }
    bool enabled = false;
    String password;
    persistence::loadAdminAuth(enabled, password);
    JsonDocument doc;
    doc["enabled"] = enabled;
    doc["hasPassword"] = !password.isEmpty();
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleOtaStatus() {
    if (!requireAuth()) {
        return;
    }
    JsonDocument doc;
    doc["version"] = FIRMWARE_VERSION;
    doc["repo"] = OTA_GITHUB_OWNER "/" OTA_GITHUB_REPO;
    doc["variant"] = VARIANT_NAME;
    doc["uuid"] = persistence::loadOrCreateDeviceUuid();
    doc["remoteSyncEnabled"] = persistence::loadRemoteSyncEnabled();
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleOtaCheck() {
    clientSeen_ = true;
    if (!requireAuth()) {
        return;
    }
    JsonDocument doc;
    bool shouldReboot = false;
    if (!onOtaCheck_) {
        doc["message"] = "OTA nicht verfuegbar";
    } else {
        auto res = onOtaCheck_();
        doc["checked"] = res.checked;
        doc["upToDate"] = res.upToDate;
        doc["updated"] = res.updated;
        doc["handoff"] = res.handoff;
        doc["latest"] = res.latestTag;
        doc["message"] = res.message;
        shouldReboot = res.updated;
    }
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
    if (shouldReboot) {
        delay(500);
        ESP.restart();
    }
}

void AdminServer::handleRemotePush() {
    clientSeen_ = true;
    if (!requireAuth()) {
        return;
    }
    JsonDocument doc;
    if (!onRemotePush_) {
        doc["ok"] = false;
        doc["queued"] = false;
        doc["message"] = "Remote-Push nicht verfügbar";
    } else {
        auto res = onRemotePush_();
        doc["ok"] = res.ok;
        doc["queued"] = res.queued;
        doc["message"] = res.message;
    }
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleRemotePull() {
    clientSeen_ = true;
    if (!requireAuth()) {
        return;
    }
    JsonDocument doc;
    if (!onRemotePull_) {
        doc["ok"] = false;
        doc["applied"] = false;
        doc["message"] = "Remote-Laden nicht verfügbar";
    } else {
        auto res = onRemotePull_();
        doc["ok"] = res.ok;
        doc["applied"] = res.applied;
        doc["message"] = res.message;
    }
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}
