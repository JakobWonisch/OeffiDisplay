#include "theft.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_timer.h>
#include <cstdio>
#include <cstring>

#include "config.h"
#include "oeffi_types.h"
#include "power.h"

namespace theft {
namespace {

constexpr uint32_t RTC_MAGIC = 0x0EFF1EEF;
constexpr size_t MAX_SCAN_RESULTS = 64;

struct BlacklistEntry {
    uint8_t bssid[6];
    int64_t expiresAtUs;  // esp_timer_get_time() survives deep sleep
};

struct RtcTheftState {
    uint32_t magic;
    uint32_t homeMissCount;
    uint8_t blacklistCount;
    BlacklistEntry blacklist[STOLEN_BLACKLIST_MAX];
};

RTC_DATA_ATTR RtcTheftState rtc;

void ensureInit() {
    if (rtc.magic != RTC_MAGIC) {
        memset(&rtc, 0, sizeof(rtc));
        rtc.magic = RTC_MAGIC;
    }
}

void formatBssid(const uint8_t* bssid, char* out) {
    std::snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", bssid[0], bssid[1],
                  bssid[2], bssid[3], bssid[4], bssid[5]);
}

bool isBlacklisted(const uint8_t* bssid) {
    int64_t now = esp_timer_get_time();
    for (uint8_t i = 0; i < rtc.blacklistCount; i++) {
        if (memcmp(rtc.blacklist[i].bssid, bssid, 6) == 0 &&
            rtc.blacklist[i].expiresAtUs > now) {
            return true;
        }
    }
    return false;
}

void blacklistBssid(const uint8_t* bssid) {
    int64_t expiry = esp_timer_get_time() + STOLEN_BLACKLIST_US;
    for (uint8_t i = 0; i < rtc.blacklistCount; i++) {
        if (memcmp(rtc.blacklist[i].bssid, bssid, 6) == 0) {
            rtc.blacklist[i].expiresAtUs = expiry;
            return;
        }
    }
    uint8_t slot = rtc.blacklistCount;
    if (slot >= STOLEN_BLACKLIST_MAX) {
        // Table full: evict the soonest-expiring entry (also covers expired ones).
        slot = 0;
        for (uint8_t i = 1; i < STOLEN_BLACKLIST_MAX; i++) {
            if (rtc.blacklist[i].expiresAtUs < rtc.blacklist[slot].expiresAtUs) {
                slot = i;
            }
        }
    } else {
        rtc.blacklistCount++;
    }
    memcpy(rtc.blacklist[slot].bssid, bssid, 6);
    rtc.blacklist[slot].expiresAtUs = expiry;
}

// Indices of scan results sorted by RSSI (strongest first).
int sortedScanIndices(int* idx, int count) {
    int n = count < static_cast<int>(MAX_SCAN_RESULTS) ? count
                                                       : static_cast<int>(MAX_SCAN_RESULTS);
    for (int i = 0; i < n; i++) {
        idx[i] = i;
    }
    for (int i = 1; i < n; i++) {
        int key = idx[i];
        int j = i - 1;
        while (j >= 0 && WiFi.RSSI(idx[j]) < WiFi.RSSI(key)) {
            idx[j + 1] = idx[j];
            j--;
        }
        idx[j + 1] = key;
    }
    return n;
}

bool homeSsidVisible(const String& homeSsid, int count) {
    for (int i = 0; i < count; i++) {
        if (WiFi.SSID(i) == homeSsid) {
            return true;
        }
    }
    return false;
}

// SSIDs can contain arbitrary bytes; JSON must be UTF-8, so keep printable
// ASCII only and cap the length.
void sanitizeSsid(const String& ssid, char* out, size_t outSize) {
    size_t o = 0;
    for (size_t i = 0; i < ssid.length() && o < outSize - 1; i++) {
        char c = ssid[i];
        out[o++] = (c >= 0x20 && c <= 0x7E) ? c : '?';
    }
    out[o] = '\0';
}

String buildPayload(const int* sortedIdx, int n, const char* viaBssid) {
    JsonDocument doc;
    doc["device"] = WiFi.macAddress();
    doc["fw"] = FIRMWARE_VERSION;
    doc["boot"] = battery_power::bootCount();
    doc["misses"] = rtc.homeMissCount;
    if (viaBssid) {
        doc["via_bssid"] = viaBssid;
    }
    JsonArray wifis = doc["wifis"].to<JsonArray>();
    int emitted = 0;
    for (int i = 0; i < n && emitted < static_cast<int>(STOLEN_PAYLOAD_MAX_NETWORKS);
         i++) {
        int k = sortedIdx[i];
        const uint8_t* bssid = WiFi.BSSID(k);
        if (!bssid) {
            continue;
        }
        JsonObject w = wifis.add<JsonObject>();
        char buf[33];
        formatBssid(bssid, buf);
        w["bssid"] = buf;
        sanitizeSsid(WiFi.SSID(k), buf, sizeof(buf));
        w["ssid"] = buf;
        w["rssi"] = WiFi.RSSI(k);
        w["ch"] = WiFi.channel(k);
        emitted++;
    }
    String out;
    serializeJson(doc, out);
    return out;
}

// POSTs the beacon. Only HTTP 204 counts as success — captive portals answer
// arbitrary requests with 200 login pages, which must not be mistaken for
// delivery.
bool sendBeacon(const String& payload) {
    WiFiClientSecure client;
    // Any reachable open network; CA pinning or NTP-synced cert validation is
    // impractical behind captive portals. Encryption without authentication
    // still beats plaintext and can't suppress the beacon to the real server.
    client.setInsecure();

    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(STOLEN_BEACON_TIMEOUT_MS);
    http.setReuse(false);

#ifdef HOMEBASE_URL_FROM_LEGACY_BEACON
    std::string url = THEFT_BEACON_URL;
#else
    std::string url = oeffi::deriveBeaconUrl(HOMEBASE_URL);
#endif
    if (url.empty() || !http.begin(client, url.c_str())) {
        return false;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("User-Agent", "OeffiDisplay-beacon/" FIRMWARE_VERSION);
    if (strlen(HOMEBASE_TOKEN) > 0) {
        http.addHeader("Authorization", "Bearer " HOMEBASE_TOKEN);
    }

    int code = http.POST(payload);
    http.end();
    Serial.printf("[theft] beacon POST -> %d\n", code);
    return code == HTTP_CODE_NO_CONTENT;
}

// Connects to an open scan result and POSTs the beacon (payload is built
// here so via_bssid names the AP that carried it). Returns true when the
// beacon was delivered.
bool tryBeaconVia(int scanIdx, const int* sortedIdx, int n) {
    const uint8_t* bssid = WiFi.BSSID(scanIdx);
    String ssid = WiFi.SSID(scanIdx);
    int channel = WiFi.channel(scanIdx);
    if (!bssid) {
        return false;
    }

    if (isBlacklisted(bssid)) {
        char mac[18];
        formatBssid(bssid, mac);
        Serial.printf("[theft] %s blacklisted, skipping\n", mac);
        return false;
    }

    Serial.printf("[theft] trying open '%s' ch %d (%d dBm)\n", ssid.c_str(), channel,
                  WiFi.RSSI(scanIdx));
    WiFi.disconnect();
    WiFi.begin(ssid.c_str(), nullptr, channel, bssid, true);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED &&
           millis() - start < STOLEN_OPEN_WIFI_TIMEOUT_MS) {
        delay(100);
    }
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[theft] association failed");
        return false;
    }

    while (WiFi.localIP() == IPAddress() &&
           millis() - start < STOLEN_OPEN_WIFI_TIMEOUT_MS + STOLEN_DHCP_TIMEOUT_MS) {
        delay(100);
    }
    if (WiFi.localIP() == IPAddress()) {
        Serial.println("[theft] no DHCP lease");
        return false;
    }
    Serial.printf("[theft] connected, ip %s\n", WiFi.localIP().toString().c_str());

    char mac[18];
    formatBssid(bssid, mac);
    if (sendBeacon(buildPayload(sortedIdx, n, mac))) {
        return true;
    }
    // Got an IP but no working path to the server: captive portal, filtered
    // egress or server down. Don't retry this AP for STOLEN_BLACKLIST_US.
    blacklistBssid(bssid);
    return false;
}

}  // namespace

bool noteHomeMiss() {
    ensureInit();
    if (rtc.homeMissCount < 0xFFFFFFFF) {
        rtc.homeMissCount++;
    }
    Serial.printf("[theft] home wifi miss #%u\n", rtc.homeMissCount);
    return rtc.homeMissCount == STOLEN_AFTER_MISSES;
}

void clearHomeMisses() {
    ensureInit();
    rtc.homeMissCount = 0;
}

bool isStolenMode() {
    ensureInit();
    return rtc.homeMissCount >= STOLEN_AFTER_MISSES;
}

bool runCycle(const String& homeSsid, const String& homePass) {
    ensureInit();
    Serial.println("[theft] stolen-mode cycle starting");

    WiFi.mode(WIFI_STA);
    WiFi.disconnect();

    int16_t scan = WiFi.scanNetworks(true /*async*/, true /*hidden*/);
    uint32_t start = millis();
    while (scan == WIFI_SCAN_RUNNING && millis() - start < STOLEN_SCAN_TIMEOUT_MS) {
        delay(100);
        scan = WiFi.scanComplete();
    }
    int count = scan > 0 ? scan : 0;
    Serial.printf("[theft] scan found %d networks\n", count);

    // The scan is needed for the beacon anyway, so checking it for the home
    // SSID is free — if the device is back home it just resumes normal duty.
    if (count > 0 && homeSsidVisible(homeSsid, count)) {
        Serial.println("[theft] home wifi visible again; reconnecting");
        WiFi.scanDelete();
        return battery_power::connectWifi(homeSsid, homePass);
    }

    int sorted[MAX_SCAN_RESULTS];
    int n = sortedScanIndices(sorted, count);

    int attempted = 0;
    for (int i = 0; i < n && attempted < static_cast<int>(STOLEN_MAX_ATTEMPTS_PER_WAKE);
         i++) {
        int k = sorted[i];
        if (WiFi.encryptionType(k) != WIFI_AUTH_OPEN || WiFi.SSID(k).isEmpty()) {
            continue;
        }
        attempted++;
        if (tryBeaconVia(k, sorted, n)) {
            WiFi.scanDelete();
            WiFi.disconnect(true);
            return false;
        }
    }
    if (attempted == 0) {
        Serial.println("[theft] no usable open networks");
    }

    WiFi.scanDelete();
    WiFi.disconnect(true);
    return false;
}

}  // namespace theft
