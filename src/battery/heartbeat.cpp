#include "heartbeat.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cstring>
#include <string>

#include "config.h"
#include "oeffi_types.h"

namespace heartbeat {
namespace {

std::string resolveUrl() {
    return strlen(HEARTBEAT_URL) > 0
               ? std::string(HEARTBEAT_URL)
               : oeffi::deriveHeartbeatUrl(HOMEBASE_URL);
}

}  // namespace

bool isConfigured() {
    std::string url = resolveUrl();
    return !url.empty() &&
           url.find("://homebase.example.com") == std::string::npos &&
           url.find("://beacon.example.com") == std::string::npos;
}

bool send() {
    if (!isConfigured()) {
        return false;
    }
    std::string url = resolveUrl();

    WiFiClientSecure client;
    client.setInsecure();

    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(HEARTBEAT_TIMEOUT_MS);
    http.setReuse(false);

    if (!http.begin(client, url.c_str())) {
        Serial.println("[heartbeat] http.begin failed");
        return false;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("User-Agent", "OeffiDisplay-heartbeat/" FIRMWARE_VERSION);
    if (strlen(HOMEBASE_TOKEN) > 0) {
        http.addHeader("Authorization", "Bearer " HOMEBASE_TOKEN);
    }

    String payload = "{\"device\":\"" + WiFi.macAddress() + "\"}";
    int code = http.POST(payload);
    http.end();
    Serial.printf("[heartbeat] POST %s -> %d\n", url.c_str(), code);
    return code == HTTP_CODE_NO_CONTENT;
}

}  // namespace heartbeat
