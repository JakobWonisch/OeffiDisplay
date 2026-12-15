#include "admin_server.h"

#include <ArduinoJson.h>

#include "config.h"
#include "generated_assets.h"
#include "oeffi_types.h"
#include "persistence.h"

AdminServer::AdminServer() : server_(WEBSERVER_PORT) {}

void AdminServer::begin(OtaTriggerCallback onOtaCheck) {
    onOtaCheck_ = std::move(onOtaCheck);

    server_.on("/", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/", HTTP_POST, [this]() { handleRoot(); });
    server_.on("/stops", HTTP_GET, [this]() { handleStops(); });
    server_.on("/start", HTTP_GET, [this]() { handleStart(); });
    server_.on("/ota/status", HTTP_GET, [this]() { handleOtaStatus(); });
    server_.on("/ota/check", HTTP_POST, [this]() { handleOtaCheck(); });
    server_.onNotFound([this]() { handleRoot(); });

    server_.begin();
    Serial.printf("[http] Admin server listening on port %u\n", WEBSERVER_PORT);
}

void AdminServer::handleClient() {
    server_.handleClient();
}

void AdminServer::handleRoot() {
    clientSeen_ = true;

    if (server_.hasArg("stops")) {
        String stopsArg = server_.arg("stops");
        auto parsed = oeffi::parseStopsQuery(std::string(stopsArg.c_str()));
        persistence::saveStops(parsed);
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
        Serial.printf("[http] Saved display mode '%s'\n",
                      oeffi::displayModeToString(displayMode).c_str());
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
    server_.sendHeader("Content-Encoding", "gzip");
    server_.sendHeader("Cache-Control", "max-age=3600");
    server_.send_P(200, "application/json; charset=utf-8",
                   reinterpret_cast<const char*>(ASSET_STOPS_JSON_GZ),
                   ASSET_STOPS_JSON_GZ_LEN);
}

void AdminServer::handleStart() {
    clientSeen_ = true;
    server_.sendHeader("Content-Encoding", "gzip");
    server_.send_P(200, "text/html; charset=utf-8",
                   reinterpret_cast<const char*>(ASSET_STARTUP_HTML_GZ),
                   ASSET_STARTUP_HTML_GZ_LEN);
    startRequested_ = true;
}

void AdminServer::handleOtaStatus() {
    JsonDocument doc;
    doc["version"] = FIRMWARE_VERSION;
    doc["repo"] = OTA_GITHUB_OWNER "/" OTA_GITHUB_REPO;
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json; charset=utf-8", out);
}

void AdminServer::handleOtaCheck() {
    JsonDocument doc;
    bool shouldReboot = false;
    if (!onOtaCheck_) {
        doc["message"] = "OTA nicht verfuegbar";
    } else {
        auto res = onOtaCheck_();
        doc["checked"] = res.checked;
        doc["updated"] = res.updated;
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
