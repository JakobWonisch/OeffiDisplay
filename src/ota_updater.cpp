#include "ota_updater.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>

#include "clock.h"
#include "config.h"
#include "github_root_cas.h"
#include "oeffi_types.h"
#include "semver.h"

namespace ota_updater {

void markCurrentFirmwareValid() {
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        Serial.println("[ota] Current firmware marked valid");
    }
}

namespace {

bool fetchLatestRelease(oeffi::ReleaseAssetInfo& outInfo, std::string& outError) {
    char apiUrl[192];
    std::snprintf(apiUrl, sizeof(apiUrl),
                  "https://api.github.com/repos/%s/%s/releases/latest",
                  OTA_GITHUB_OWNER, OTA_GITHUB_REPO);

    WiFiClientSecure client;
    client.setCACert(GITHUB_ROOT_CAS);

    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setReuse(false);

    if (!http.begin(client, apiUrl)) {
        outError = "Verbindung zu GitHub fehlgeschlagen";
        return false;
    }
    http.addHeader("User-Agent", "OeffiDisplay-ESP32/" FIRMWARE_VERSION);
    http.addHeader("Accept", "application/vnd.github+json");

    int code = http.GET();
    if (code == HTTP_CODE_NOT_FOUND) {
        http.end();
        outError = "Kein GitHub Release vorhanden";
        return false;
    }
    if (code != HTTP_CODE_OK) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "GitHub API Fehler (%d)", code);
        outError = buf;
        http.end();
        return false;
    }

    JsonDocument filter = oeffi::makeGitHubReleaseFilter();
    JsonDocument doc;
    DeserializationError err =
        deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();

    if (err != DeserializationError::Ok) {
        outError = "Release JSON konnte nicht gelesen werden";
        return false;
    }

    outInfo = oeffi::extractReleaseAsset(doc, OTA_ASSET_NAME);
    if (!outInfo.found) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Kein %s Asset im Release", OTA_ASSET_NAME);
        outError = buf;
        return false;
    }
    return true;
}

bool downloadAndFlash(const oeffi::ReleaseAssetInfo& asset, Display& display,
                      std::string& outError) {
    WiFiClientSecure client;
    client.setCACert(GITHUB_ROOT_CAS);

    HTTPClient http;
    http.setTimeout(30000);
    http.setReuse(false);
    // GitHub redirects release asset downloads to objects.githubusercontent.com
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

    if (!http.begin(client, asset.downloadUrl.c_str())) {
        outError = "Download-Verbindung fehlgeschlagen";
        return false;
    }
    http.addHeader("User-Agent", "OeffiDisplay-ESP32/" FIRMWARE_VERSION);

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "Download fehlgeschlagen (%d)", code);
        outError = buf;
        http.end();
        return false;
    }

    int contentLength = http.getSize();
    size_t expectedSize = contentLength > 0 ? static_cast<size_t>(contentLength) : asset.size;
    if (expectedSize == 0) {
        outError = "Ungueltige Dateigroesse";
        http.end();
        return false;
    }

    if (!Update.begin(expectedSize, U_FLASH)) {
        outError = "Nicht genug Flash fuer OTA";
        http.end();
        return false;
    }

    display.showOtaProgress(asset.tagName.c_str(), 0);

    WiFiClient* stream = http.getStreamPtr();
    uint8_t buf[1024];
    size_t written = 0;
    int lastPercent = -1;
    uint32_t lastDataMs = millis();

    while (http.connected() && written < expectedSize) {
        size_t avail = stream->available();
        if (avail > 0) {
            size_t toRead = avail < sizeof(buf) ? avail : sizeof(buf);
            int n = stream->readBytes(buf, toRead);
            if (n > 0) {
                if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
                    outError = "Flash-Schreibfehler";
                    Update.abort();
                    http.end();
                    return false;
                }
                written += static_cast<size_t>(n);
                lastDataMs = millis();

                int pct = static_cast<int>((written * 100ULL) / expectedSize);
                if (pct != lastPercent && (pct - lastPercent >= 5 || pct == 100)) {
                    lastPercent = pct;
                    display.showOtaProgress(asset.tagName.c_str(), pct);
                }
            }
        } else {
            if (millis() - lastDataMs > 15000) {
                outError = "Download-Timeout";
                Update.abort();
                http.end();
                return false;
            }
            delay(5);
        }
    }

    http.end();

    if (written != expectedSize || !Update.end(true)) {
        outError = "OTA-Abschluss fehlgeschlagen";
        Update.abort();
        return false;
    }

    return true;
}

}  // namespace

OtaCheckResult checkAndApply(Display& display, bool rebootOnSuccess) {
    OtaCheckResult res;
    Serial.printf("[ota] Checking GitHub releases for %s/%s (current v%s)\n",
                  OTA_GITHUB_OWNER, OTA_GITHUB_REPO, FIRMWARE_VERSION);

    oeffi::ReleaseAssetInfo asset;
    std::string err;
    if (!fetchLatestRelease(asset, err)) {
        Serial.printf("[ota] Check failed: %s\n", err.c_str());
        res.message = err;
        return res;
    }

    res.checked = true;
    res.latestTag = asset.tagName;

    if (!oeffi::isNewerVersion(FIRMWARE_VERSION, asset.tagName)) {
        Serial.printf("[ota] Up to date (latest: %s)\n", asset.tagName.c_str());
        res.message = "Aktuell (v" FIRMWARE_VERSION ")";
        return res;
    }

    Serial.printf("[ota] Updating v%s -> %s (%u bytes)\n",
                  FIRMWARE_VERSION, asset.tagName.c_str(),
                  static_cast<unsigned>(asset.size));

    if (!downloadAndFlash(asset, display, err)) {
        Serial.printf("[ota] Update failed: %s\n", err.c_str());
        res.message = err;
        return res;
    }

    res.updated = true;
    res.message = "Update installiert, Neustart...";
    display.showLines("Update fertig!", asset.tagName.c_str(), "Neustart...");
    if (rebootOnSuccess) {
        delay(1000);
        ESP.restart();
    }
    return res;
}

OtaCheckResult runInteractiveCheck(Display& display) {
    display.showLines("Update-Prüfung", "Suche Update...", "v" FIRMWARE_VERSION);

    if (oeffi_clock::minutesOfDay() < 0) {
        oeffi_clock::syncTime(NTP_SYNC_TIMEOUT_MS);
    }
    if (oeffi_clock::minutesOfDay() < 0) {
        Serial.println("[ota] NTP sync failed during interactive check");
        display.showLines("Update-Prüfung", "Zeit-Sync", "fehlgeschlagen");
        delay(3000);
        OtaCheckResult r;
        r.message = "Zeit-Sync fehlgeschlagen";
        return r;
    }

    OtaCheckResult res = checkAndApply(display, true);  // reboots on success
    if (res.checked) {
        std::string latestLine =
            res.latestTag.empty()
                ? ""
                : oeffi::utf8Truncate("GitHub: " + res.latestTag, DISPLAY_CHARACTERS);
        display.showLines("Firmware aktuell", "v" FIRMWARE_VERSION, latestLine.c_str());
    } else {
        std::string errLine = oeffi::utf8Truncate(res.message, DISPLAY_CHARACTERS);
        display.showLines("Update Fehler", errLine.c_str());
    }
    delay(3000);
    return res;
}

}  // namespace ota_updater
