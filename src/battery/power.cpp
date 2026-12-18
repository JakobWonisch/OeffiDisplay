#include "power.h"

#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <cstring>

#include "config.h"
#include "networking.h"

namespace battery_power {
namespace {

constexpr uint32_t RTC_MAGIC = 0x0EFF1006;
constexpr int64_t DAY_US = 86400LL * 1000000LL;
RTC_DATA_ATTR RtcState rtc;

void storeWifiParams() {
    uint8_t* bssid = WiFi.BSSID();
    if (bssid) {
        rtc.wifiChannel = WiFi.channel();
        memcpy(rtc.wifiBssid, bssid, sizeof(rtc.wifiBssid));
        rtc.wifiParamsValid = 1;
    }
}

}  // namespace

void begin() {
    int64_t now = esp_timer_get_time();
    if (rtc.magic != RTC_MAGIC) {
        memset(&rtc, 0, sizeof(rtc));
        rtc.magic = RTC_MAGIC;
        rtc.departureIndex = -1;  // first render starts at the next departure
        rtc.wakesSinceFetch = FETCH_EVERY_N_WAKES;  // fetch on the first wake
        rtc.estClockUs = -1;      // no local-clock estimate until first NTP sync
    } else {
        // Tick the cached countdowns and the local-clock estimate by the
        // slept interval. The requested interval (recorded by sleepDeep) is
        // the bound: if esp_timer under-runs through deep sleep, fall back
        // to it; if it overshoots wildly, clamp so a glitch can't eat the
        // whole cache.
        int64_t expectedUs = rtc.lastSleepUs > 0
                                 ? rtc.lastSleepUs
                                 : static_cast<int64_t>(WAKE_INTERVAL_US);
        int64_t elapsedUs = now - rtc.lastWakeUs;
        if (elapsedUs < expectedUs || elapsedUs > 3 * expectedUs) {
            elapsedUs = expectedUs;
        }
        for (size_t i = 0; i < rtc.departureCount; i++) {
            rtc.departures[i].remainingUs -= elapsedUs;
        }
        rtc.fullRefreshElapsedUs += elapsedUs;
        rtc.otaElapsedUs += elapsedUs;
        if (rtc.estClockUs >= 0) {
            rtc.estClockUs += elapsedUs;
            while (rtc.estClockUs >= DAY_US) {
                rtc.estClockUs -= DAY_US;
            }
        }
        Serial.printf("[wake] elapsed=%lldms wakesSinceFetch=%u\n",
                      static_cast<long long>(elapsedUs / 1000),
                      static_cast<unsigned>(rtc.wakesSinceFetch));
    }
    rtc.lastWakeUs = now;
    rtc.wakesSinceFetch++;
    rtc.bootCount++;
    pinMode(REED_SWITCH_PIN, INPUT_PULLUP);
}

bool isReedClosed() {
    return digitalRead(REED_SWITCH_PIN) == REED_CLOSED_LEVEL;
}

bool connectWifi(const String& ssid, const String& password) {
    if (WiFi.status() == WL_CONNECTED) {
        return true;  // already up (no-sleep test loop keeps the link alive)
    }
    networking::stopHotspot();
    WiFi.mode(WIFI_STA);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);

    if (rtc.wifiParamsValid) {
        Serial.printf("[wifi] Fast connect to '%s' (ch %u)\n", ssid.c_str(), rtc.wifiChannel);
        WiFi.begin(ssid.c_str(), password.c_str(), rtc.wifiChannel, rtc.wifiBssid, true);
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_FAST_TIMEOUT_MS) {
            delay(50);
        }
    }

    if (WiFi.status() != WL_CONNECTED) {
        if (rtc.wifiParamsValid) {
            Serial.println("[wifi] Fast connect failed; falling back to full scan");
            rtc.wifiParamsValid = 0;
            WiFi.disconnect();
        }
        Serial.printf("[wifi] Connecting to '%s'...\n", ssid.c_str());
        WiFi.begin(ssid.c_str(), password.c_str());
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_CONNECT_TIMEOUT_MS) {
            delay(100);
        }
    }

    if (WiFi.status() == WL_CONNECTED) {
        storeWifiParams();
        Serial.printf("[wifi] Connected to '%s' (%s)\n", ssid.c_str(),
                      WiFi.localIP().toString().c_str());
        return true;
    }
    Serial.println("[wifi] Connect failed");
    return false;
}

void markFirmwareValidOnce() {
    if (strncmp(rtc.markedFwVersion, FIRMWARE_VERSION, sizeof(rtc.markedFwVersion)) == 0) {
        return;
    }
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        strncpy(rtc.markedFwVersion, FIRMWARE_VERSION, sizeof(rtc.markedFwVersion) - 1);
        rtc.markedFwVersion[sizeof(rtc.markedFwVersion) - 1] = '\0';
        Serial.println("[ota] Current firmware marked valid");
    }
}

bool isFetchDue() {
    return rtc.wakesSinceFetch >= FETCH_EVERY_N_WAKES;
}

void noteFetchAttempt() {
    rtc.wakesSinceFetch = 0;
}

void storeDepartures(const std::vector<oeffi::Departure>& departures) {
    size_t n = departures.size() < CACHED_DEPARTURES_MAX ? departures.size()
                                                       : CACHED_DEPARTURES_MAX;
    for (size_t i = 0; i < n; i++) {
        auto& c = rtc.departures[i];
        c.remainingUs = static_cast<int64_t>(departures[i].countdown) * 60LL * 1000000LL;
        strncpy(c.line, departures[i].line.c_str(), sizeof(c.line) - 1);
        c.line[sizeof(c.line) - 1] = '\0';
        strncpy(c.direction, departures[i].direction.c_str(), sizeof(c.direction) - 1);
        c.direction[sizeof(c.direction) - 1] = '\0';
        strncpy(c.trip, departures[i].trip.c_str(), sizeof(c.trip) - 1);
        c.trip[sizeof(c.trip) - 1] = '\0';
    }
    rtc.departureCount = n;
    rtc.wakesSinceFetch = 0;
}

std::vector<oeffi::Departure> loadDepartures() {
    std::vector<oeffi::Departure> out;
    out.reserve(rtc.departureCount);
    for (size_t i = 0; i < rtc.departureCount; i++) {
        int64_t remaining = rtc.departures[i].remainingUs;
        if (remaining <= 0) {
            continue;  // departed: the row moves on to the one after next
        }
        oeffi::Departure d;
        d.line = rtc.departures[i].line;
        d.direction = rtc.departures[i].direction;
        d.trip = rtc.departures[i].trip;
        d.countdown = static_cast<int>((remaining + 59999999LL) / 60000000LL);
        out.push_back(std::move(d));
    }
    return out;
}

void syncLocalClock(int minutesOfDay, int seconds) {
    rtc.estClockUs =
        (static_cast<int64_t>(minutesOfDay) * 60LL + seconds) * 1000000LL;
}

int estMinutesOfDay() {
    if (rtc.estClockUs < 0) {
        return -1;
    }
    return static_cast<int>(rtc.estClockUs / 60000000LL);
}

void pagingState(uint32_t& page, int32_t& departureIndex) {
    page = rtc.page;
    departureIndex = rtc.departureIndex;
}

void setPagingState(uint32_t page, int32_t departureIndex) {
    rtc.page = page;
    rtc.departureIndex = departureIndex;
}

bool isOtaCheckDue() {
    return rtc.otaElapsedUs >= static_cast<int64_t>(OTA_CHECK_INTERVAL_US);
}

void noteOtaCheck() {
    rtc.otaElapsedUs = 0;
}

bool isFullRefreshDue() {
    return rtc.fullRefreshElapsedUs >=
           static_cast<int64_t>(EINK_FULL_REFRESH_INTERVAL_US);
}

void noteFullRefresh() {
    rtc.fullRefreshElapsedUs = 0;
}

uint32_t bootCount() {
    return rtc.bootCount;
}

void markSleepRequest(uint64_t intervalUs) {
    rtc.lastSleepUs = static_cast<int64_t>(intervalUs);
}

[[noreturn]] void sleepDeep(uint64_t intervalUs) {
    rtc.lastSleepUs = static_cast<int64_t>(intervalUs);
    esp_sleep_enable_timer_wakeup(intervalUs);

    if (!isReedClosed()) {
        // A closed reed switch would fire the GPIO wakeup immediately after
        // entering sleep, so only arm it while the switch is open. The ESP32-C3
        // has no ext0/ext1; deep-sleep GPIO wakeup only works on RTC pins
        // (GPIO0-5). Internal pull-up is configured automatically based on the
        // wakeup level; an external pull-up is still recommended for LOW wake.
        esp_deep_sleep_enable_gpio_wakeup(1ULL << REED_SWITCH_PIN,
                                          ESP_GPIO_WAKEUP_GPIO_LOW);
    } else {
        Serial.println("[sleep] Reed switch still closed; reed wake skipped");
    }

    Serial.printf("[sleep] Deep sleep for %llus\n",
                  static_cast<unsigned long long>(intervalUs / 1000000ULL));
    Serial.flush();
    esp_deep_sleep_start();
}

}  // namespace battery_power
