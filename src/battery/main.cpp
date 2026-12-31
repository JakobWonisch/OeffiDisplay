#include <Arduino.h>
#include <WiFi.h>
#include <esp_sleep.h>

#include "admin_server.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "display_state.h"
#include "heartbeat.h"
#include "networking.h"
#include "ota_updater.h"
#include "persistence.h"
#include "power.h"
#include "realtime_client.h"
#include "remote_config_client.h"
#include "semver.h"
#include "theft.h"

namespace {

Display display;
AdminServer adminServer;

// Runs the AP + admin web server until the user hits /start, triggers a
// hotspot OTA hand-off, the initial window elapses without a client, or the
// hard cap is reached. Returns true when an OTA check hand-off was requested.
bool runSetupPortal() {
    bool otaRequested = false;
    uint32_t lastDrawMs = 0;
    networking::startHotspot();
    adminServer.begin(
        [&otaRequested]() -> ota_updater::OtaCheckResult {
            ota_updater::OtaCheckResult r;
            String ssid, pass;
            if (!persistence::loadWifiCredentials(ssid, pass)) {
                r.message = "Kein WLAN gespeichert";
                return r;
            }
            otaRequested = true;
            r.handoff = true;
            r.message = "Prüfe Update über WLAN – Status am Display";
            return r;
        },
        [&lastDrawMs](uint8_t rot) {
            display.setRotation(rot);
            lastDrawMs = 0;
        },
        []() { battery_power::resetConfigRetry(); },
        []() -> remote_config_client::PushResult {
            remote_config_client::PushResult r;
            if (!remote_config_client::isConfigured()) {
                r.message = "Kein Server konfiguriert";
                return r;
            }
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
            battery_power::resetConfigRetry();
            r.ok = true;
            r.queued = true;
            r.message = "Nicht mit WLAN verbunden – wird bei nächster WLAN-Verbindung gesendet";
            return r;
        },
        []() -> remote_config_client::PullResult {
            remote_config_client::PullResult r;
            if (!remote_config_client::isConfigured()) {
                r.message = "Kein Server konfiguriert";
                return r;
            }
            r.message = "Nicht mit WLAN verbunden – Laden nur im Heim-WLAN möglich";
            return r;
        });
    display.showWifiSetup(AP_UPTIME_AFTER_BOOT_MS / 1000, false);

    uint32_t start = millis();
    while (true) {
        adminServer.handleClient();
        uint32_t now = millis();
        uint32_t elapsed = now - start;

        if (otaRequested || adminServer.wasStartRequested()) {
            delay(300);  // Allow HTTP response to flush before closing AP
            break;
        }
        if ((!adminServer.wasClientSeen() && elapsed >= AP_UPTIME_AFTER_BOOT_MS) ||
            elapsed >= SETUP_PORTAL_MAX_MS) {
            break;
        }

        if (now - lastDrawMs >= 1000) {
            lastDrawMs = now;
            int secsLeft =
                elapsed < AP_UPTIME_AFTER_BOOT_MS
                    ? static_cast<int>((AP_UPTIME_AFTER_BOOT_MS - elapsed + 500) / 1000)
                    : 0;
            display.showWifiSetup(secsLeft, adminServer.wasClientSeen());
        }
        delay(10);
    }
    networking::stopHotspot();
    return otaRequested;
}

// Serves the admin page over the already-connected home Wi-Fi (mDNS + LAN IP)
// until /start is requested, the initial window elapses without a client, or
// the hard cap is reached. Inline /ota/check runs directly over Wi-Fi.
void runLanSetupPortal() {
    networking::startMdns();
    String ipStr = WiFi.localIP().toString();
    uint32_t lastDrawMs = 0;
    bool drewKeepOpen = false;
    adminServer.begin(
        []() -> ota_updater::OtaCheckResult {
            oeffi_clock::syncTime(NTP_SYNC_TIMEOUT_MS);
            int minOfDay = oeffi_clock::minutesOfDay();
            if (minOfDay < 0) {
                ota_updater::OtaCheckResult r;
                r.message = "Zeit-Sync fehlgeschlagen";
                return r;
            }
            if (minOfDay >= OTA_DAILY_CHECK_MIN) {
                battery_power::noteOtaCheck(oeffi_clock::localDayKey());
            }
            return ota_updater::checkAndApply(display, false);
        },
        [&lastDrawMs, &drewKeepOpen](uint8_t rot) {
            display.setRotation(rot);
            lastDrawMs = 0;
            drewKeepOpen = false;
        },
        []() { battery_power::resetConfigRetry(); },
        []() -> remote_config_client::PushResult {
            auto res = remote_config_client::pushLocalConfig();
            if (res.ok) {
                battery_power::resetConfigRetry();
                int dayKey = oeffi_clock::localDayKey();
                if (dayKey >= 0) {
                    battery_power::noteConfigSync(dayKey);
                }
            }
            return res;
        },
        [&lastDrawMs, &drewKeepOpen]() -> remote_config_client::PullResult {
            auto res = remote_config_client::pullServerConfig();
            if (res.ok) {
                battery_power::resetConfigRetry();
                int dayKey = oeffi_clock::localDayKey();
                if (dayKey >= 0) {
                    battery_power::noteConfigSync(dayKey);
                }
            }
            if (res.applied) {
                display.setRotation(persistence::loadDisplayRotation());
                lastDrawMs = 0;
                drewKeepOpen = false;
            }
            return res;
        });
    display.showLanSetup(ipStr.c_str(), AP_UPTIME_AFTER_BOOT_MS / 1000, false);

    uint32_t start = millis();
    while (true) {
        adminServer.handleClient();
        uint32_t now = millis();
        uint32_t elapsed = now - start;

        if (adminServer.wasStartRequested()) {
            delay(300);  // Allow startup.html response to flush
            break;
        }
        if ((!adminServer.wasClientSeen() && elapsed >= AP_UPTIME_AFTER_BOOT_MS) ||
            elapsed >= SETUP_PORTAL_MAX_MS) {
            break;
        }

        bool keepOpen = adminServer.wasClientSeen();
        if ((!keepOpen && now - lastDrawMs >= 1000) || (keepOpen && !drewKeepOpen)) {
            lastDrawMs = now;
            drewKeepOpen = keepOpen;
            int secsLeft =
                elapsed < AP_UPTIME_AFTER_BOOT_MS
                    ? static_cast<int>((AP_UPTIME_AFTER_BOOT_MS - elapsed + 500) / 1000)
                    : 0;
            display.showLanSetup(ipStr.c_str(), secsLeft, keepOpen);
        }
        delay(10);
    }
}

// Daily OTA check. TLS cert validation needs real time, so sync NTP first.
// On failure we just return; the next check is due one day later.
void runDailyOtaCheck() {
    oeffi_clock::syncTime(NTP_SYNC_TIMEOUT_MS);
    if (time(nullptr) < 1700000000) {
        Serial.println("[ota] NTP sync failed; skipping check, retry tomorrow");
        return;
    }
    ota_updater::checkAndApply(display);  // reboots on success
}

// Runs remote config sync and updates RTC retry/daily state. Returns true when
// a new config from the server was applied locally.
bool runRemoteConfigSync(int dayKey) {
    if (!persistence::loadRemoteSyncEnabled()) {
        return false;
    }
    bool applied = false;
    auto res = remote_config_client::sync(&applied);
    if (res == remote_config_client::SyncResult::Synced) {
        battery_power::resetConfigRetry();
        battery_power::noteConfigSync(dayKey);
    } else if (res == remote_config_client::SyncResult::RetryNeeded ||
               res == remote_config_client::SyncResult::Error) {
        battery_power::noteConfigRetryFailed();
    }
    if (applied) {
        display.setRotation(persistence::loadDisplayRotation());
    }
    return applied;
}

// Fetches departures into the RTC cache. Returns false when the fetch
// failed (previous cache is kept) or no stops are configured.
bool fetchAndCache() {
    auto stops = persistence::loadStops();
    if (stops.empty()) {
        return false;
    }
    std::vector<oeffi::Departure> departures;
    std::string error;
    if (!realtime_client::fetchDepartures(stops, departures, &error)) {
        Serial.printf("[fetch] failed: %s\n", error.c_str());
        return false;
    }
    battery_power::storeDepartures(departures);
    int year, mon, day, h, m, s;
    if (oeffi_clock::localDateTimeNow(year, mon, day, h, m, s) ||
        battery_power::estLocalDateTime(year, mon, day, h, m, s)) {
        battery_power::recordRefreshTime(year, mon, day, h, m, s);
    }
    Serial.printf("[fetch] cached %u departures\n",
                  static_cast<unsigned>(departures.size()));
    return true;
}

void maybeSendHeartbeat() {
    if (!heartbeat::isConfigured() || !battery_power::isHeartbeatDue()) {
        return;
    }
    if (heartbeat::send()) {
        battery_power::noteHeartbeatSent();
    } else {
        battery_power::noteHeartbeatFailure();
    }
}

// Advances the RTC paging state and repaints the changed field windows from
// the cached departures — no Wi-Fi involved. Returns true when at least one
// departure row was shown.
bool renderDepartureRows(bool haveCreds, bool fetchFailed) {
    if (persistence::loadStops().empty()) {
        display.showLines("Keine Station", "ausgewählt");
        return false;
    }

    uint32_t page;
    int32_t departureIndex;
    battery_power::pagingState(page, departureIndex);
    page++;

    auto departures = battery_power::loadDepartures();
    oeffi::DepartureRow rows[EINK_SLOTS_PER_PAGE];
    size_t numPages =
        oeffi::departureRows(departures, page, rows, EINK_SLOTS_PER_PAGE);
    if (numPages > 0 && page >= numPages) {
        page = 0;
        numPages =
            oeffi::departureRows(departures, page, rows, EINK_SLOTS_PER_PAGE);
    }

    if (numPages == 0) {
        battery_power::setPagingState(0, -1);
        if (!haveCreds) {
            display.showLines("WLAN nicht", "konfiguriert");
        } else if (fetchFailed) {
            display.showLines("WLAN Fehler", "kein Empfang");
        } else {
            display.showLines("Keine", "Abfahrten");
        }
        return false;
    }

    battery_power::setPagingState(page, departureIndex);
    if (battery_power::isFullRefreshDue()) {
        display.requestFullRefresh();
        battery_power::noteFullRefresh();
    }
    char refreshStr[24] = "";
    int year, mon, day, h, m, s;
    if (battery_power::lastRefreshTime(year, mon, day, h, m, s)) {
        std::snprintf(refreshStr, sizeof(refreshStr),
                      "%04d-%02d-%02d %02d:%02d:%02d", year, mon, day, h, m, s);
    }
    display.showDepartureRows(rows, EINK_SLOTS_PER_PAGE, refreshStr);
    return true;
}

}  // namespace

// TEST BUILD: keep the MCU awake and loop the wake cycle on a timer instead
// of deep-sleeping, to isolate whether deep sleep itself causes the e-ink
// artifacts. The panel still hibernates + resumes each cycle.
constexpr bool NO_SLEEP_TEST = false;

// One wake cycle: setup portal if needed, quiet-time eval, conditional fetch,
// departure render. Returns the requested sleep interval in µs.
uint64_t runWakeCycle(esp_sleep_wakeup_cause_t cause, bool coldBoot,
                      String& wifiSsid, String& wifiPass, bool& haveCreds) {
    bool needsSetup =
        cause == ESP_SLEEP_WAKEUP_GPIO || battery_power::isReedClosed();

    haveCreds = persistence::loadWifiCredentials(wifiSsid, wifiPass);
    bool manualOtaRequested = false;
    bool wifiConnected = false;
    bool forceFetch = false;
    bool alreadyFetched = false;
    bool fetchFailed = false;

    if (!haveCreds) {
        display.showLines("Kein WLAN", "gespeichert");
        manualOtaRequested = runSetupPortal();
        haveCreds = persistence::loadWifiCredentials(wifiSsid, wifiPass);
        forceFetch = haveCreds;
    } else if (needsSetup) {
        // Reed switch with saved creds: prefer serving the config page on the
        // configured Wi-Fi (oeffi.local + live OTA); fall back to the hotspot
        // only when that network is unreachable.
        std::string truncSsid =
            oeffi::utf8Truncate(wifiSsid.c_str(), DISPLAY_CHARACTERS);
        display.showLines("Setup", "Verbinde mit", truncSsid.c_str());
        if (battery_power::connectWifi(wifiSsid, wifiPass)) {
            theft::clearHomeMisses();
            battery_power::markFirmwareValidOnce();
            runLanSetupPortal();
            String newSsid, newPass;
            haveCreds = persistence::loadWifiCredentials(newSsid, newPass);
            bool sameCreds = haveCreds && newSsid == wifiSsid && newPass == wifiPass;
            wifiConnected = sameCreds && networking::isWifiConnected();
            wifiSsid = newSsid;
            wifiPass = newPass;
            forceFetch = haveCreds;
        } else {
            String prevSsid = wifiSsid;
            String prevPass = wifiPass;
            manualOtaRequested = runSetupPortal();
            haveCreds = persistence::loadWifiCredentials(wifiSsid, wifiPass);
            bool credsChanged = haveCreds && (wifiSsid != prevSsid || wifiPass != prevPass);
            if (!manualOtaRequested && !credsChanged) {
                alreadyFetched = true;
                fetchFailed = true;
            } else {
                forceFetch = haveCreds;
            }
        }
    } else if (coldBoot) {
        // Cold boot with saved creds: connect to home Wi-Fi; if unavailable,
        // start the hotspot setup portal so Wi-Fi can be reconfigured.
        if (battery_power::connectWifi(wifiSsid, wifiPass)) {
            wifiConnected = true;
            theft::clearHomeMisses();
            battery_power::markFirmwareValidOnce();
        } else {
            String prevSsid = wifiSsid;
            String prevPass = wifiPass;
            manualOtaRequested = runSetupPortal();
            haveCreds = persistence::loadWifiCredentials(wifiSsid, wifiPass);
            bool credsChanged = haveCreds && (wifiSsid != prevSsid || wifiPass != prevPass);
            if (!manualOtaRequested && !credsChanged) {
                alreadyFetched = true;
                fetchFailed = true;
            } else {
                forceFetch = haveCreds;
            }
        }
    }

    if (manualOtaRequested && haveCreds) {
        std::string truncSsid =
            oeffi::utf8Truncate(wifiSsid.c_str(), DISPLAY_CHARACTERS);
        display.showLines("Update-Prüfung", "Verbinde mit", truncSsid.c_str());
        battery_power::noteFetchAttempt();
        alreadyFetched = true;
        if (battery_power::connectWifi(wifiSsid, wifiPass)) {
            theft::clearHomeMisses();
            battery_power::markFirmwareValidOnce();
            ota_updater::runInteractiveCheck(display);  // reboots on update
            int year, mon, day, h, m, s;
            if (oeffi_clock::localDateTimeNow(year, mon, day, h, m, s)) {
                battery_power::syncLocalClock(year, mon, day, h * 60 + m, s);
                if (h * 60 + m >= OTA_DAILY_CHECK_MIN) {
                    battery_power::noteOtaCheck(oeffi_clock::localDayKey());
                }
            }
            fetchFailed = !fetchAndCache();
            maybeSendHeartbeat();
        } else {
            display.showLines("Update-Prüfung", "WLAN Fehler", truncSsid.c_str());
            delay(3000);
            fetchFailed = true;
        }
    }

    // Quiet time: only wake+check every `quiet.intervalMin` minutes. The wall
    // clock comes from SNTP; until it syncs, fall back to the RTC-carried
    // local-time estimate (ticked by the slept interval on every wake).
    auto quiet = persistence::loadQuietTime();
    int minutesOfDay = oeffi_clock::minutesOfDay();
    if (minutesOfDay < 0) {
        minutesOfDay = battery_power::estMinutesOfDay();
    }
    bool quietActive =
        oeffi::isQuietTime(minutesOfDay, quiet.startMin, quiet.endMin);

    int fineRefreshSec = persistence::loadFineRefreshSec();
    auto cachedDepartures = battery_power::loadDepartures();
    int refreshIntervalSec = oeffi::selectRefreshIntervalSec(
        cachedDepartures, COARSE_REFRESH_INTERVAL_SEC, fineRefreshSec,
        FINE_REFRESH_THRESHOLD_MIN);
    uint64_t fetchIntervalUs =
        quietActive
            ? static_cast<uint64_t>(quiet.intervalMin) * 60ULL * 1000000ULL
            : static_cast<uint64_t>(refreshIntervalSec) * 1000000ULL;
    bool fetchDue = wifiConnected || forceFetch || theft::isStolenMode() ||
                    (haveCreds && battery_power::isFetchDue(fetchIntervalUs));
    bool heartbeatDue =
        haveCreds && heartbeat::isConfigured() && battery_power::isHeartbeatDue();
    if (!alreadyFetched && (fetchDue || heartbeatDue)) {
        if (fetchDue) {
            battery_power::noteFetchAttempt();
        }
        bool connected =
            wifiConnected || battery_power::connectWifi(wifiSsid, wifiPass);
        if (connected) {
            theft::clearHomeMisses();
            battery_power::markFirmwareValidOnce();
            // Every Wi-Fi wake is a cheap chance to keep the wall clock
            // (quiet time) fed; the RTC estimate gets re-seeded on success.
            oeffi_clock::syncTime(TIME_SYNC_TIMEOUT_MS);
            int year, mon, day, h, m, s;
            if (oeffi_clock::localDateTimeNow(year, mon, day, h, m, s)) {
                battery_power::syncLocalClock(year, mon, day, h * 60 + m, s);
                // Re-evaluate with the now-valid wall clock so this wake's
                // sleep length already honors the quiet window.
                quietActive = oeffi::isQuietTime(h * 60 + m, quiet.startMin,
                                                 quiet.endMin);
            }
            if (fetchDue) {
                fetchFailed = !fetchAndCache();
            }
            maybeSendHeartbeat();
            int dayKey = oeffi_clock::localDayKey();
            int curMin = oeffi_clock::minutesOfDay();
            bool ranOtaCheck = false;
            if (!oeffi::isDevVersion(FIRMWARE_VERSION)) {
                if (battery_power::isOtaCheckDue(dayKey, curMin)) {
                    battery_power::noteOtaCheck(dayKey);
                    runDailyOtaCheck();  // reboots if an update was installed
                    ranOtaCheck = true;
                }
            }
            // Remote config sync on battery:
            // 1) Immediately after daily OTA check completes (and on the first
            //    Wi-Fi wake after an OTA reboot / cold boot).
            // 2) Whenever local edits are pending (respecting staggered retry).
            bool startupSyncDue =
                !battery_power::hasSyncedConfigSinceBoot() &&
                battery_power::isConfigRetryDue();
            bool configDue =
                ranOtaCheck || startupSyncDue ||
                (oeffi::isDevVersion(FIRMWARE_VERSION) &&
                 battery_power::isConfigSyncDue(dayKey, curMin));
            bool dirtyRetryDue =
                persistence::isConfigDirty() && battery_power::isConfigRetryDue();
            if (configDue || dirtyRetryDue) {
                if (runRemoteConfigSync(dayKey)) {
                    quiet = persistence::loadQuietTime();
                    int nowMin = oeffi_clock::minutesOfDay();
                    if (nowMin < 0) {
                        nowMin = battery_power::estMinutesOfDay();
                    }
                    quietActive = nowMin >= 0 &&
                                  oeffi::isQuietTime(nowMin, quiet.startMin,
                                                     quiet.endMin);
                    fetchFailed = !fetchAndCache();
                }
            }
        } else {
            bool enteredStolenMode = theft::noteHomeMiss();
            if (theft::isStolenMode()) {
                if (enteredStolenMode) {
                    // E-ink keeps its image through deep sleep: flag the
                    // device as reported stolen to whoever is looking at it.
                    display.showLines("GERAET ALS", "GESTOHLEN", "GEMELDET");
                }
                connected = theft::runCycle(wifiSsid, wifiPass);
                if (connected) {
                    theft::clearHomeMisses();
                    battery_power::markFirmwareValidOnce();
                    fetchFailed = !fetchAndCache();
                    maybeSendHeartbeat();
                } else {
                    display.hibernate();
                    battery_power::sleepDeep(STOLEN_WAKE_INTERVAL_US);
                }
            }
            // A single home miss just keeps showing the cached departures;
            // the fetch retries on the next interval.
        }
    }

    bool hadDepartures = renderDepartureRows(haveCreds, fetchFailed);

    uint64_t sleepUs =
        quietActive
            ? static_cast<uint64_t>(quiet.intervalMin) * 60ULL * 1000000ULL
            : (hadDepartures ? WAKE_INTERVAL_US : IDLE_WAKE_INTERVAL_US);
    if (haveCreds && !theft::isStolenMode() && heartbeat::isConfigured()) {
        uint64_t hbRem = battery_power::heartbeatRemainingUs();
        if (hbRem > 0 && hbRem < sleepUs) {
            sleepUs = hbRem < WAKE_INTERVAL_US ? WAKE_INTERVAL_US : hbRem;
        }
    }
    return sleepUs;
}

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.printf("\n[main] OeffiDisplay battery v%s waking...\n", FIRMWARE_VERSION);

    battery_power::begin();

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    Serial.printf("[main] Wakeup cause: %d\n", static_cast<int>(cause));

    // Deep-sleep wakes resume the panel without clearing; only a cold boot
    // shows the version splash.
    bool coldBoot =
        cause != ESP_SLEEP_WAKEUP_TIMER && cause != ESP_SLEEP_WAKEUP_GPIO;
    display.begin(coldBoot);

    String wifiSsid, wifiPass;
    bool haveCreds = false;
    uint64_t sleepUs =
        runWakeCycle(cause, coldBoot, wifiSsid, wifiPass, haveCreds);
    display.hibernate();

    if (NO_SLEEP_TEST) {
        // Mimic deep sleep: delay for the requested interval, then run the
        // same wake sequence (RTC tick, panel resume, wake cycle). The MCU
        // and panel stay powered; only the timing is preserved.
        while (true) {
            battery_power::markSleepRequest(sleepUs);
            delay(sleepUs / 1000);
            battery_power::begin();
            display.begin(false);
            sleepUs = runWakeCycle(ESP_SLEEP_WAKEUP_TIMER, false, wifiSsid,
                                   wifiPass, haveCreds);
            display.hibernate();
        }
    }
    battery_power::sleepDeep(sleepUs);
}

void loop() {}
