#include "remote_config_client.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <cstdio>
#include <cstring>
#include <string>

#include "config.h"
#include "persistence.h"
#include "remote_config.h"

namespace remote_config_client {

namespace {

bool beginRequest(HTTPClient& http,
                  WiFiClient& plainClient,
                  WiFiClientSecure& tlsClient,
                  const std::string& url,
                  const std::string& secret) {
    http.useHTTP10(true);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setReuse(false);

    bool ok = false;
    if (url.rfind("https://", 0) == 0) {
        tlsClient.setInsecure();
        ok = http.begin(tlsClient, url.c_str());
    } else {
        ok = http.begin(plainClient, url.c_str());
    }
    if (!ok) {
        return false;
    }

    http.addHeader("User-Agent", "OeffiDisplay-config/" FIRMWARE_VERSION);
    http.addHeader("X-Device-Secret", secret.c_str());
    http.addHeader("X-Device-Variant", VARIANT_NAME);
    http.addHeader("X-Firmware-Version", FIRMWARE_VERSION);
    if (std::strlen(HOMEBASE_TOKEN) > 0) {
        http.addHeader("Authorization", "Bearer " HOMEBASE_TOKEN);
    }
    return true;
}

oeffi::ServerConfigFetchStatus getServerConfig(const std::string& url,
                                               const std::string& secret,
                                               const oeffi::RemoteConfig& defaults,
                                               oeffi::RemoteConfig& outCfg,
                                               int* outHttpCode = nullptr) {
    if (outHttpCode != nullptr) {
        *outHttpCode = 0;
    }
    WiFiClient plainClient;
    WiFiClientSecure tlsClient;
    HTTPClient http;
    if (!beginRequest(http, plainClient, tlsClient, url, secret)) {
        Serial.println("[config] GET http.begin failed");
        return oeffi::ServerConfigFetchStatus::Error;
    }

    int code = http.GET();
    if (outHttpCode != nullptr) {
        *outHttpCode = code;
    }
    Serial.printf("[config] GET -> %d\n", code);
    if (code == HTTP_CODE_NOT_FOUND) {
        http.end();
        return oeffi::ServerConfigFetchStatus::NotFound;
    }
    if (code != HTTP_CODE_OK) {
        http.end();
        return oeffi::ServerConfigFetchStatus::Error;
    }

    String body = http.getString();
    http.end();

    if (!oeffi::remoteConfigFromJson(std::string(body.c_str()), outCfg, defaults)) {
        Serial.println("[config] Failed to parse server config JSON");
        return oeffi::ServerConfigFetchStatus::Error;
    }
    return oeffi::ServerConfigFetchStatus::Ok;
}

bool putLocalConfig(const std::string& url,
                    const std::string& secret,
                    const oeffi::RemoteConfig& localCfg,
                    oeffi::RemoteConfig* outEchoedCfg = nullptr,
                    int* outHttpCode = nullptr) {
    if (outHttpCode != nullptr) {
        *outHttpCode = 0;
    }
    WiFiClient plainClient;
    WiFiClientSecure tlsClient;
    HTTPClient http;
    if (!beginRequest(http, plainClient, tlsClient, url, secret)) {
        Serial.println("[config] PUT http.begin failed");
        return false;
    }
    http.addHeader("Content-Type", "application/json");

    std::string payload = oeffi::remoteConfigToJson(localCfg);
    int code = http.PUT(reinterpret_cast<uint8_t*>(const_cast<char*>(payload.data())),
                        payload.size());
    if (outHttpCode != nullptr) {
        *outHttpCode = code;
    }
    Serial.printf("[config] PUT -> %d\n", code);
    if (code != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    if (outEchoedCfg != nullptr) {
        String body = http.getString();
        http.end();
        if (!oeffi::remoteConfigFromJson(std::string(body.c_str()), *outEchoedCfg,
                                         localCfg)) {
            Serial.println("[config] Failed to parse PUT echo JSON");
            return false;
        }
        return true;
    }

    http.end();
    return true;
}

bool isValidConfigUrl(const std::string& url) {
    return !url.empty() &&
           url.find("://homebase.example.com") == std::string::npos;
}

}  // namespace

bool isConfigured() {
    std::string url =
        oeffi::deriveConfigApiUrl(HOMEBASE_URL, "00000000-0000-0000-0000-000000000000");
    return isValidConfigUrl(url);
}

SyncResult sync(bool* outConfigApplied) {
    if (outConfigApplied != nullptr) {
        *outConfigApplied = false;
    }
    if (!persistence::loadRemoteSyncEnabled()) {
        return SyncResult::Disabled;
    }

    std::string uuid = persistence::loadOrCreateDeviceUuid();
    std::string secret = persistence::loadOrCreateDeviceSecret();
    std::string url = oeffi::deriveConfigApiUrl(HOMEBASE_URL, uuid);
    if (!isValidConfigUrl(url)) {
        Serial.println("[config] No valid config API URL");
        return SyncResult::Disabled;
    }

    oeffi::RemoteConfig localCfg = persistence::loadRemoteConfig();
    bool dirty = persistence::isConfigDirty();

    oeffi::RemoteConfig serverCfg;
    auto fetchStatus = getServerConfig(url, secret, localCfg, serverCfg);
    const oeffi::RemoteConfig* serverPtr =
        fetchStatus == oeffi::ServerConfigFetchStatus::Ok ? &serverCfg : nullptr;

    auto decision = oeffi::decideConfigSync(dirty, localCfg, fetchStatus, serverPtr);
    switch (decision) {
        case oeffi::ConfigSyncDecision::ClearDirty:
            persistence::setConfigDirty(false);
            Serial.println("[config] Server matches local; dirty flag cleared");
            return SyncResult::Synced;

        case oeffi::ConfigSyncDecision::RetryUploadWithBackoff: {
            // Local edit wins: ignore server config and push local config.
            // Clear dirty only once the server confirms the exact local config.
            oeffi::RemoteConfig echoed;
            if (putLocalConfig(url, secret, localCfg, &echoed) && echoed == localCfg) {
                persistence::setConfigDirty(false);
                Serial.println("[config] Local config pushed and confirmed by server");
                return SyncResult::Synced;
            }
            Serial.println("[config] Local config not yet matched on server; will retry");
            return SyncResult::RetryNeeded;
        }

        case oeffi::ConfigSyncDecision::UploadLocalConfig:
            if (putLocalConfig(url, secret, localCfg)) {
                Serial.println("[config] Registered device and uploaded initial config");
                return SyncResult::Synced;
            }
            return SyncResult::Error;

        case oeffi::ConfigSyncDecision::ApplyServerConfig:
            if (!persistence::saveRemoteConfig(serverCfg)) {
                Serial.println("[config] Failed to persist server config to NVS");
                return SyncResult::Error;
            }
            if (outConfigApplied != nullptr) {
                *outConfigApplied = true;
            }
            Serial.println("[config] Applied updated config from server");
            return SyncResult::Synced;

        case oeffi::ConfigSyncDecision::NoOp:
            return fetchStatus == oeffi::ServerConfigFetchStatus::Ok
                       ? SyncResult::Synced
                       : SyncResult::Error;
    }
    return SyncResult::Error;
}

PushResult pushLocalConfig() {
    PushResult res;
    std::string uuid = persistence::loadOrCreateDeviceUuid();
    std::string secret = persistence::loadOrCreateDeviceSecret();
    std::string url = oeffi::deriveConfigApiUrl(HOMEBASE_URL, uuid);
    if (!isValidConfigUrl(url)) {
        res.message = "Kein Server konfiguriert";
        return res;
    }

    oeffi::RemoteConfig localCfg = persistence::loadRemoteConfig();
    oeffi::RemoteConfig echoed;
    int httpCode = 0;
    if (!putLocalConfig(url, secret, localCfg, &echoed, &httpCode)) {
        if (httpCode > 0) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Senden fehlgeschlagen (HTTP %d)", httpCode);
            res.message = buf;
        } else {
            res.message = "Server nicht erreichbar";
        }
        return res;
    }
    if (!(echoed == localCfg)) {
        res.message = "Server-Antwort stimmt nicht überein";
        return res;
    }

    persistence::setConfigDirty(false);
    Serial.println("[config] Manual push of local config confirmed by server");
    res.ok = true;
    res.message = "Konfiguration an Server gesendet";
    return res;
}

PullResult pullServerConfig() {
    PullResult res;
    std::string uuid = persistence::loadOrCreateDeviceUuid();
    std::string secret = persistence::loadOrCreateDeviceSecret();
    std::string url = oeffi::deriveConfigApiUrl(HOMEBASE_URL, uuid);
    if (!isValidConfigUrl(url)) {
        res.message = "Kein Server konfiguriert";
        return res;
    }

    oeffi::RemoteConfig localCfg = persistence::loadRemoteConfig();
    oeffi::RemoteConfig serverCfg;
    int httpCode = 0;
    auto fetchStatus = getServerConfig(url, secret, localCfg, serverCfg, &httpCode);
    if (fetchStatus == oeffi::ServerConfigFetchStatus::NotFound) {
        res.message = "Keine Konfiguration auf dem Server vorhanden";
        return res;
    }
    if (fetchStatus != oeffi::ServerConfigFetchStatus::Ok) {
        if (httpCode > 0) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Laden fehlgeschlagen (HTTP %d)", httpCode);
            res.message = buf;
        } else {
            res.message = "Server nicht erreichbar";
        }
        return res;
    }

    if (serverCfg == localCfg) {
        persistence::setConfigDirty(false);
        Serial.println("[config] Manual pull: local config already matches server");
        res.ok = true;
        res.applied = false;
        res.message = "Bereits aktuell – keine Änderungen auf dem Server";
        return res;
    }

    if (!persistence::saveRemoteConfig(serverCfg)) {
        Serial.println("[config] Manual pull: failed to persist server config to NVS");
        res.message = "Speichern der Konfiguration fehlgeschlagen";
        return res;
    }

    persistence::setConfigDirty(false);
    Serial.println("[config] Manual pull: applied config from server");
    res.ok = true;
    res.applied = true;
    res.message = "Konfiguration vom Server geladen – Seite wird neu geladen...";
    return res;
}

}  // namespace remote_config_client
