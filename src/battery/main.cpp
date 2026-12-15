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
oeffi::DisplayState displayState(DISPLAY_CHARACTERS, REALTIME_NUMBER_DEPARTURES);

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

void refreshDepartures() {
    if (battery_power::isFullRefreshDue()) {
        display.requestFullRefresh();
    }
    auto stops = persistence::loadStops();
    if (stops.empty()) {
        display.showLines("Keine Station", "ausgewählt");
        return;
    }
    std::vector<oeffi::Departure> departures;
    std::string error;
    if (realtime_client::fetchDepartures(stops, departures, &error)) {
        auto frame = displayState.update(departures, persistence::loadDisplayMode());
        display.showFrame(frame);
    } else {
        std::string truncErr = oeffi::utf8Truncate(error, DISPLAY_CHARACTERS);
        display.showLines("Loading failed", truncErr.c_str());
    }
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.printf("\n[main] OeffiDisplay battery v%s waking...\n", FIRMWARE_VERSION);

    battery_power::begin();
    display.begin();

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    Serial.printf("[main] Wakeup cause: %d\n", static_cast<int>(cause));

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

    bool connected = haveCreds && battery_power::connectWifi(wifiSsid, wifiPass);

    if (connected) {
        theft::clearHomeMisses();
    } else if (haveCreds) {
        bool enteredStolenMode = theft::noteHomeMiss();
        if (theft::isStolenMode()) {
            if (enteredStolenMode) {
                // E-ink keeps its image through deep sleep: flag the device as
                // reported stolen to whoever is looking at it.
                display.showLines("GERAET ALS", "GESTOHLEN", "GEMELDET");
            }
            connected = theft::runCycle(wifiSsid, wifiPass);
            if (connected) {
                theft::clearHomeMisses();
            } else {
                display.hibernate();
                battery_power::sleepDeep(STOLEN_WAKE_INTERVAL_US);
            }
        }
    }

    if (!connected) {
        display.showLines("WLAN Fehler", haveCreds ? "kein Empfang" : "nicht konfig.");
        delay(500);  // Let the e-ink refresh finish before hibernating
        display.hibernate();
        battery_power::sleepUntilNextWake();
    }

    battery_power::markFirmwareValidOnce();
    refreshDepartures();

    if (battery_power::isOtaCheckDue()) {
        runDailyOtaCheck();
    }

    display.hibernate();
    battery_power::sleepUntilNextWake();
}

void loop() {}
