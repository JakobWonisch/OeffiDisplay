#include <Arduino.h>

#include "admin_server.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "display_state.h"
#include "networking.h"
#include "ota_updater.h"
#include "persistence.h"
#include "realtime_client.h"
#include "remote_config.h"
#include "remote_config_client.h"
#include "semver.h"

namespace {

enum class AppMode {
    AP_SETUP,
    WIFI_CONNECTING,
    RUNNING,
};

Display display;
AdminServer adminServer;
oeffi::DisplayState displayState(DISPLAY_CHARACTERS, REALTIME_NUMBER_DEPARTURES);

AppMode mode = AppMode::AP_SETUP;
uint32_t apStartMs = 0;
uint32_t lastApDrawMs = 0;
uint32_t lastWifiDrawMs = 0;
uint32_t lastRealtimeMs = 0;
uint32_t lastStarAnimMs = 0;
uint32_t wifiConnectedAtMs = 0;
uint32_t lastOtaCheckMs = 0;
uint32_t lastConfigSyncMs = 0;
uint32_t configRetryAttempt = 0;
uint32_t nextConfigRetryMs = 0;
uint32_t activePollMs = REALTIME_INTERVAL_MS;  // quiet time stretches this
bool initialOtaDone = false;
bool initialConfigSyncDone = false;
int lastDailyOtaDay = -1;
bool otaHandoffRequested = false;
bool pendingManualOta = false;
bool firmwareMarkedValid = false;
bool lastFrameValid = false;
bool starLeft = false;
oeffi::DisplayFrame lastFrame;

String wifiSsid;
String wifiPass;

void enterWifiConnecting() {
    networking::stopHotspot();
    if (!persistence::loadWifiCredentials(wifiSsid, wifiPass)) {
        Serial.println("[main] No Wi-Fi credentials stored; staying in AP setup");
        networking::startHotspot();
        mode = AppMode::AP_SETUP;
        apStartMs = millis();
        display.showLines("Kein WLAN", "gespeichert", "WIFI:", AP_SSID);
        return;
    }
    networking::startWifiStation(wifiSsid, wifiPass);
    mode = AppMode::WIFI_CONNECTING;
    lastWifiDrawMs = 0;
}

void enterRunning() {
    mode = AppMode::RUNNING;
    wifiConnectedAtMs = millis();
    lastRealtimeMs = 0;  // Fetch immediately
    networking::startMdns();
    oeffi_clock::syncTime(0);  // async; quiet-time checks wait for a valid clock

    if (!firmwareMarkedValid) {
        ota_updater::markCurrentFirmwareValid();
        firmwareMarkedValid = true;
    }

    String ipStr = WiFi.localIP().toString();
    std::string truncSsid = oeffi::utf8Truncate(wifiSsid.c_str(), DISPLAY_CHARACTERS);
    Serial.printf("[main] Connected to '%s' (%s)\n", wifiSsid.c_str(), ipStr.c_str());

    if (pendingManualOta) {
        pendingManualOta = false;
        initialOtaDone = true;
        lastOtaCheckMs = millis();
        ota_updater::runInteractiveCheck(display);
        int dayKey = oeffi_clock::localDayKey();
        if (dayKey >= 0 && oeffi_clock::minutesOfDay() >= OTA_DAILY_CHECK_MIN) {
            lastDailyOtaDay = dayKey;
        }
        return;
    }

    display.showLines(truncSsid.c_str(), "verbunden!", ipStr.c_str());
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.printf("\n[main] OeffiDisplay v%s booting...\n", FIRMWARE_VERSION);

    display.begin();
    networking::startHotspot();

    adminServer.begin([]() -> ota_updater::OtaCheckResult {
        if (!networking::isWifiConnected()) {
            ota_updater::OtaCheckResult r;
            String ssid, pass;
            if (!persistence::loadWifiCredentials(ssid, pass)) {
                r.message = "Kein WLAN gespeichert";
                return r;
            }
            otaHandoffRequested = true;
            r.handoff = true;
            r.message = "Prüfe Update über WLAN – Status am Display";
            return r;
        }
        if (oeffi_clock::minutesOfDay() < 0) {
            oeffi_clock::syncTime(NTP_SYNC_TIMEOUT_MS);
            if (oeffi_clock::minutesOfDay() < 0) {
                ota_updater::OtaCheckResult r;
                r.message = "Zeit-Sync fehlgeschlagen";
                return r;
            }
        }
        lastOtaCheckMs = millis();
        initialOtaDone = true;
        int dayKey = oeffi_clock::localDayKey();
        if (dayKey >= 0 && oeffi_clock::minutesOfDay() >= OTA_DAILY_CHECK_MIN) {
            lastDailyOtaDay = dayKey;
        }
        return ota_updater::checkAndApply(display, false);
    },
    [](uint8_t rot) {
        display.setRotation(rot);
        if (mode == AppMode::RUNNING && lastFrameValid) {
            display.showFrame(lastFrame, starLeft);
        } else if (mode == AppMode::AP_SETUP) {
            lastApDrawMs = 0;
        }
    },
    []() {
        configRetryAttempt = 0;
        nextConfigRetryMs = 0;
        lastRealtimeMs = 0;
    },
    []() -> remote_config_client::PushResult {
        if (!remote_config_client::isConfigured()) {
            remote_config_client::PushResult r;
            r.message = "Kein Server konfiguriert";
            return r;
        }
        if (!networking::isWifiConnected()) {
            remote_config_client::PushResult r;
            String ssid, pass;
            if (!persistence::loadWifiCredentials(ssid, pass)) {
                r.message = "Kein WLAN gespeichert";
                return r;
            }
            if (!persistence::loadRemoteSyncEnabled()) {
                r.message = "Nicht mit WLAN verbunden – Remote-Sync aktivieren oder über WLAN senden";
                return r;
            }
            persistence::setConfigDirty(true);
            configRetryAttempt = 0;
            nextConfigRetryMs = 0;
            r.ok = true;
            r.queued = true;
            r.message = "Nicht mit WLAN verbunden – wird nach Verbindung gesendet";
            return r;
        }
        auto res = remote_config_client::pushLocalConfig();
        if (res.ok) {
            configRetryAttempt = 0;
            nextConfigRetryMs = 0;
            lastConfigSyncMs = millis();
            initialConfigSyncDone = true;
        }
        return res;
    },
    []() -> remote_config_client::PullResult {
        if (!remote_config_client::isConfigured()) {
            remote_config_client::PullResult r;
            r.message = "Kein Server konfiguriert";
            return r;
        }
        if (!networking::isWifiConnected()) {
            remote_config_client::PullResult r;
            r.message = "Nicht mit WLAN verbunden – bitte zuerst über WLAN verbinden";
            return r;
        }
        auto res = remote_config_client::pullServerConfig();
        if (res.ok) {
            configRetryAttempt = 0;
            nextConfigRetryMs = 0;
            lastConfigSyncMs = millis();
            initialConfigSyncDone = true;
        }
        if (res.applied) {
            display.setRotation(persistence::loadDisplayRotation());
            lastRealtimeMs = 0;
        }
        return res;
    });

    apStartMs = millis();
    mode = AppMode::AP_SETUP;
    display.showWifiSetup(AP_UPTIME_AFTER_BOOT_MS / 1000, false);
}

void loop() {
    adminServer.handleClient();
    uint32_t now = millis();

    switch (mode) {
        case AppMode::AP_SETUP: {
            if (otaHandoffRequested) {
                otaHandoffRequested = false;
                pendingManualOta = true;
                delay(300);  // Allow /ota/check JSON response to flush
                enterWifiConnecting();
                break;
            }

            if (adminServer.wasStartRequested()) {
                adminServer.resetStartRequested();
                delay(300);  // Allow startup.html response to flush
                enterWifiConnecting();
                break;
            }

            uint32_t elapsed = now - apStartMs;
            if (!adminServer.wasClientSeen() && elapsed >= AP_UPTIME_AFTER_BOOT_MS) {
                Serial.println("[main] Setup window elapsed; connecting to Wi-Fi");
                enterWifiConnecting();
                break;
            }

            if (now - lastApDrawMs >= 1000) {
                lastApDrawMs = now;
                int secsLeft =
                    elapsed < AP_UPTIME_AFTER_BOOT_MS
                        ? static_cast<int>((AP_UPTIME_AFTER_BOOT_MS - elapsed + 500) / 1000)
                        : 0;
                display.showWifiSetup(secsLeft, adminServer.wasClientSeen());
            }
            delay(10);
            break;
        }

        case AppMode::WIFI_CONNECTING: {
            if (networking::isWifiConnected()) {
                enterRunning();
                break;
            }

            if (lastWifiDrawMs == 0 || now - lastWifiDrawMs >= 2000) {
                lastWifiDrawMs = now;
                std::string truncSsid = oeffi::utf8Truncate(wifiSsid.c_str(), DISPLAY_CHARACTERS);
                if (pendingManualOta) {
                    display.showLines("Update-Prüfung", "Verbinde mit", truncSsid.c_str());
                } else {
                    display.showLines("Verbinde mit", truncSsid.c_str());
                }
            }
            delay(50);
            break;
        }

        case AppMode::RUNNING: {
            if (adminServer.wasStartRequested()) {
                adminServer.resetStartRequested();
                delay(300);  // Allow startup.html response to flush
                enterWifiConnecting();
                break;
            }

            if (!networking::isWifiConnected()) {
                Serial.println("[main] Wi-Fi lost; reconnecting...");
                mode = AppMode::WIFI_CONNECTING;
                lastWifiDrawMs = 0;
                break;
            }

            if (lastRealtimeMs == 0 || now - lastRealtimeMs >= activePollMs) {
                lastRealtimeMs = now;
                auto quiet = persistence::loadQuietTime();
                activePollMs =
                    oeffi::isQuietTime(oeffi_clock::minutesOfDay(), quiet.startMin,
                                       quiet.endMin)
                        ? static_cast<uint32_t>(quiet.intervalMin) * 60000UL
                        : REALTIME_INTERVAL_MS;
                auto stops = persistence::loadStops();
                if (stops.empty()) {
                    lastFrameValid = false;
                    display.showLines("Keine Station", "ausgewählt");
                } else {
                    std::vector<oeffi::Departure> departures;
                    std::string error;
                    if (realtime_client::fetchDepartures(stops, departures, &error)) {
                        lastFrame =
                            displayState.update(departures, persistence::loadDisplayMode());
                        lastFrameValid = true;
                        starLeft = false;
                        display.showFrame(lastFrame);
                    } else {
                        lastFrameValid = false;
                        std::string truncErr =
                            oeffi::utf8Truncate(error, DISPLAY_CHARACTERS);
                        display.showLines("WLAN Fehler", truncErr.c_str());
                    }
                }
            }

            // Wiggle the '*' of a currently-departing slot between " *" and "* ".
            if (lastFrameValid && now - lastStarAnimMs >= DEPARTING_STAR_ANIM_MS &&
                (lastFrame.slots[0].departingNow || lastFrame.slots[1].departingNow)) {
                lastStarAnimMs = now;
                starLeft = !starLeft;
                display.showFrame(lastFrame, starLeft);
            }

            // Auto-pull OTA check: 15 s after boot, every 6 h, and daily at 03:00.
            // Skipped on dev builds (e.g. 0.0.0-dev); manual checks still work.
            if (!oeffi::isDevVersion(FIRMWARE_VERSION)) {
                int dayKey = oeffi_clock::localDayKey();
                int minOfDay = oeffi_clock::minutesOfDay();
                bool dueForInitial = !initialOtaDone && (now - wifiConnectedAtMs >= OTA_INITIAL_DELAY_MS);
                bool dueForPeriodic = initialOtaDone && (now - lastOtaCheckMs >= OTA_CHECK_INTERVAL_MS);
                bool dueForDaily =
                    oeffi::isDailyOtaDue(dayKey, minOfDay, OTA_DAILY_CHECK_MIN, lastDailyOtaDay);
                if (dueForInitial || dueForPeriodic || dueForDaily) {
                    if (oeffi_clock::minutesOfDay() < 0) {
                        oeffi_clock::syncTime(NTP_SYNC_TIMEOUT_MS);
                        dayKey = oeffi_clock::localDayKey();
                        minOfDay = oeffi_clock::minutesOfDay();
                    }
                    initialOtaDone = true;
                    lastOtaCheckMs = now;
                    if (dayKey >= 0 && minOfDay >= OTA_DAILY_CHECK_MIN) {
                        lastDailyOtaDay = dayKey;
                    }
                    ota_updater::checkAndApply(display);
                }
            }

            // Remote config sync: push local edits immediately (with staggered
            // retry until server matches), otherwise check hourly.
            if (persistence::loadRemoteSyncEnabled()) {
                if (persistence::isConfigDirty()) {
                    if (nextConfigRetryMs == 0 ||
                        static_cast<int32_t>(now - nextConfigRetryMs) >= 0) {
                        auto res = remote_config_client::sync();
                        if (res == remote_config_client::SyncResult::Synced) {
                            configRetryAttempt = 0;
                            nextConfigRetryMs = 0;
                            lastConfigSyncMs = now;
                            initialConfigSyncDone = true;
                        } else if (res == remote_config_client::SyncResult::RetryNeeded ||
                                   res == remote_config_client::SyncResult::Error) {
                            uint32_t delaySec =
                                oeffi::configSyncBackoffSec(configRetryAttempt++);
                            nextConfigRetryMs = now + delaySec * 1000UL;
                        } else if (res == remote_config_client::SyncResult::Disabled) {
                            nextConfigRetryMs = now + CONFIG_SYNC_INTERVAL_MS;
                        }
                    }
                } else if (!initialConfigSyncDone ||
                           now - lastConfigSyncMs >= CONFIG_SYNC_INTERVAL_MS) {
                    lastConfigSyncMs = now;
                    initialConfigSyncDone = true;
                    bool applied = false;
                    remote_config_client::sync(&applied);
                    if (applied) {
                        display.setRotation(persistence::loadDisplayRotation());
                        lastRealtimeMs = 0;
                    }
                }
            }

            delay(10);
            break;
        }
    }
}
