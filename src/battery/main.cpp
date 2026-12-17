#include <Arduino.h>
#include <esp_sleep.h>

#include "admin_server.h"
#include "config.h"
#include "display.h"
#include "display_state.h"
#include "networking.h"
#include "ota_updater.h"
#include "persistence.h"
#include "power.h"
#include "realtime_client.h"
#include "theft.h"

namespace {

Display display;
AdminServer adminServer;

// Runs the AP + admin web server until the user hits /start, the initial
// window elapses without a client, or the hard cap is reached.
void runSetupPortal() {
    networking::startHotspot();
    adminServer.begin([]() -> ota_updater::OtaCheckResult {
        if (!networking::isWifiConnected()) {
            ota_updater::OtaCheckResult r;
            r.message = "Kein WLAN verbunden";
            return r;
        }
        return ota_updater::checkAndApply(display, false);
    });
    display.showWifiSetup(AP_UPTIME_AFTER_BOOT_MS / 1000, false);

    uint32_t start = millis();
    uint32_t lastDrawMs = 0;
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
}

// Daily OTA check. TLS cert validation needs real time, so sync NTP first.
// On failure we just return; the next check is due one day later.
void runDailyOtaCheck() {
    configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
    uint32_t start = millis();
    while (time(nullptr) < 1700000000 && millis() - start < NTP_SYNC_TIMEOUT_MS) {
        delay(100);
    }
    if (time(nullptr) < 1700000000) {
        Serial.println("[ota] NTP sync failed; skipping check, retry tomorrow");
        return;
    }
    ota_updater::checkAndApply(display);  // reboots on success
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
    Serial.printf("[fetch] cached %u departures\n",
                  static_cast<unsigned>(departures.size()));
    return true;
}

// Advances the RTC paging state and repaints the changed field windows from
// the cached departures — no Wi-Fi involved.
void renderDepartureRows(bool haveCreds, bool fetchFailed) {
    if (persistence::loadStops().empty()) {
        display.showLines("Keine Station", "ausgewählt");
        return;
    }

    uint32_t page;
    int32_t departureIndex;
    battery_power::pagingState(page, departureIndex);
    departureIndex++;
    if (departureIndex >= static_cast<int32_t>(REALTIME_NUMBER_DEPARTURES)) {
        departureIndex = 0;
        page++;
    }

    auto departures = battery_power::loadDepartures();
    oeffi::DepartureRow rows[EINK_SLOTS_PER_PAGE];
    size_t numPages = oeffi::departureRows(departures, page, departureIndex, rows,
                                           EINK_SLOTS_PER_PAGE);
    if (numPages > 0 && page >= numPages) {
        page = 0;
        numPages = oeffi::departureRows(departures, page, departureIndex, rows,
                                        EINK_SLOTS_PER_PAGE);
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
        return;
    }

    battery_power::setPagingState(page, departureIndex);
    if (battery_power::isFullRefreshDue()) {
        display.requestFullRefresh();
        battery_power::noteFullRefresh();
    }
    display.showDepartureRows(rows, EINK_SLOTS_PER_PAGE);
}

}  // namespace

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

    bool needsSetup =
        cause == ESP_SLEEP_WAKEUP_GPIO || battery_power::isReedClosed();

    String wifiSsid, wifiPass;
    bool haveCreds = persistence::loadWifiCredentials(wifiSsid, wifiPass);
    if (needsSetup || !haveCreds) {
        if (!needsSetup) {
            display.showLines("Kein WLAN", "gespeichert");
        }
        runSetupPortal();
        haveCreds = persistence::loadWifiCredentials(wifiSsid, wifiPass);
    }

    bool fetchFailed = false;
    if (theft::isStolenMode() || (haveCreds && battery_power::isFetchDue())) {
        battery_power::noteFetchAttempt();
        bool connected = battery_power::connectWifi(wifiSsid, wifiPass);
        if (connected) {
            theft::clearHomeMisses();
            battery_power::markFirmwareValidOnce();
            fetchFailed = !fetchAndCache();
            if (battery_power::isOtaCheckDue()) {
                battery_power::noteOtaCheck();
                runDailyOtaCheck();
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
                } else {
                    display.hibernate();
                    battery_power::sleepDeep(STOLEN_WAKE_INTERVAL_US);
                }
            }
            // A single home miss just keeps showing the cached departures;
            // the fetch retries on the next interval.
        }
    }

    renderDepartureRows(haveCreds, fetchFailed);

    display.hibernate();
    battery_power::sleepUntilNextWake();
}

void loop() {}
