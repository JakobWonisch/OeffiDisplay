#include "power.h"

#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <climits>
#include <cstring>

#include "config.h"
#include "display_state.h"
#include "networking.h"
#include "remote_config.h"

namespace battery_power {
namespace {

constexpr uint32_t RTC_MAGIC = 0x0EFF100A;
constexpr int64_t DAY_US = 86400LL * 1000000LL;
RTC_DATA_ATTR RtcState rtc;

void advanceLocalDate(int16_t& year, uint8_t& month, uint8_t& day) {
    static constexpr uint8_t DAYS_IN_MONTH[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    uint8_t maxDay = (month >= 1 && month <= 12) ? DAYS_IN_MONTH[month - 1] : 31;
    if (month == 2 && leap) {
        maxDay = 29;
    }
    if (day < maxDay) {
        day++;
        return;
    }
    day = 1;
    if (month < 12) {
        month++;
        return;
    }
    month = 1;
    year++;
}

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
        rtc.departureIndex = -1;       // first render starts at the next departure
        rtc.fetchElapsedUs = INT64_MAX;  // fetch immediately on the first wake
        rtc.heartbeatElapsedUs = INT64_MAX;  // send heartbeat on the first Wi-Fi wake
        rtc.estClockUs = -1;           // no local-clock estimate until first NTP sync
        rtc.lastOtaDayKey = -1;
        rtc.lastConfigSyncDayKey = -1;
        rtc.configRetryElapsedUs = INT64_MAX;
        rtc.configRetryAttempt = 0;
        rtc.lastRefreshSecOfDay = -1;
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
        bool usedFallback = false;
        if (elapsedUs < expectedUs || elapsedUs > 3 * expectedUs) {
            elapsedUs = expectedUs;
            usedFallback = true;
        }
        for (size_t i = 0; i < rtc.departureCount; i++) {
            rtc.departures[i].remainingUs -= elapsedUs;
        }
        rtc.fullRefreshElapsedUs += elapsedUs;
        if (rtc.fetchElapsedUs < INT64_MAX - elapsedUs) {
            rtc.fetchElapsedUs += elapsedUs;
        } else {
            rtc.fetchElapsedUs = INT64_MAX;
        }
        if (rtc.configRetryElapsedUs < INT64_MAX - elapsedUs) {
            rtc.configRetryElapsedUs += elapsedUs;
        } else {
            rtc.configRetryElapsedUs = INT64_MAX;
        }
        int64_t heartbeatDeltaUs = elapsedUs;
        if (usedFallback && rtc.lastAwakeUs > 0) {
            heartbeatDeltaUs += rtc.lastAwakeUs;
        }
        if (rtc.heartbeatElapsedUs < INT64_MAX - heartbeatDeltaUs) {
            rtc.heartbeatElapsedUs += heartbeatDeltaUs;
        } else {
            rtc.heartbeatElapsedUs = INT64_MAX;
        }
        rtc.lastAwakeUs = 0;
        if (rtc.estClockUs >= 0) {
            rtc.estClockUs += elapsedUs;
            while (rtc.estClockUs >= DAY_US) {
                rtc.estClockUs -= DAY_US;
                if (rtc.estYear > 0) {
                    advanceLocalDate(rtc.estYear, rtc.estMonth, rtc.estDay);
                }
            }
        }
        Serial.printf("[wake] elapsed=%lldms fetchElapsed=%lldms\n",
                      static_cast<long long>(elapsedUs / 1000),
                      static_cast<long long>(rtc.fetchElapsedUs / 1000));
    }
    rtc.lastWakeUs = now;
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

bool isFetchDue(uint64_t intervalUs) {
    return rtc.fetchElapsedUs >= static_cast<int64_t>(intervalUs);
}

void noteFetchAttempt() {
    rtc.fetchElapsedUs = 0;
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
    rtc.fetchElapsedUs = 0;
}

std::vector<oeffi::Departure> loadDepartures() {
    std::vector<oeffi::Departure> out;
    out.reserve(rtc.departureCount);
    for (size_t i = 0; i < rtc.departureCount; i++) {
        int cd = oeffi::cachedCountdownMinutes(rtc.departures[i].remainingUs);
        if (cd < 0) {
            continue;  // departed: the row moves on to the one after next
        }
        oeffi::Departure d;
        d.line = rtc.departures[i].line;
        d.direction = rtc.departures[i].direction;
        d.trip = rtc.departures[i].trip;
        d.countdown = cd;
        out.push_back(std::move(d));
    }
    return out;
}

void syncLocalClock(int year, int month, int day, int minutesOfDay,
                    int seconds) {
    rtc.estYear = static_cast<int16_t>(year);
    rtc.estMonth = static_cast<uint8_t>(month);
    rtc.estDay = static_cast<uint8_t>(day);
    rtc.estClockUs =
        (static_cast<int64_t>(minutesOfDay) * 60LL + seconds) * 1000000LL;
}

int estMinutesOfDay() {
    if (rtc.estClockUs < 0) {
        return -1;
    }
    return static_cast<int>(rtc.estClockUs / 60000000LL);
}

bool estLocalDateTime(int& year, int& month, int& day, int& hour, int& minute,
                      int& second) {
    if (rtc.estClockUs < 0 || rtc.estYear <= 0) {
        return false;
    }
    year = rtc.estYear;
    month = rtc.estMonth;
    day = rtc.estDay;
    int totalSec = static_cast<int>((rtc.estClockUs / 1000000LL) % 86400LL);
    hour = totalSec / 3600;
    minute = (totalSec % 3600) / 60;
    second = totalSec % 60;
    return true;
}

void recordRefreshTime(int year, int month, int day, int hour, int minute,
                       int second) {
    rtc.lastRefreshYear = static_cast<int16_t>(year);
    rtc.lastRefreshMonth = static_cast<uint8_t>(month);
    rtc.lastRefreshDay = static_cast<uint8_t>(day);
    rtc.lastRefreshSecOfDay = hour * 3600 + minute * 60 + second;
}

bool lastRefreshTime(int& year, int& month, int& day, int& hour, int& minute,
                     int& second) {
    if (rtc.lastRefreshSecOfDay < 0 || rtc.lastRefreshYear <= 0) {
        return false;
    }
    year = rtc.lastRefreshYear;
    month = rtc.lastRefreshMonth;
    day = rtc.lastRefreshDay;
    hour = rtc.lastRefreshSecOfDay / 3600;
    minute = (rtc.lastRefreshSecOfDay % 3600) / 60;
    second = rtc.lastRefreshSecOfDay % 60;
    return true;
}

void pagingState(uint32_t& page, int32_t& departureIndex) {
    page = rtc.page;
    departureIndex = rtc.departureIndex;
}

void setPagingState(uint32_t page, int32_t departureIndex) {
    rtc.page = page;
    rtc.departureIndex = departureIndex;
}

bool isOtaCheckDue(int localDayKey, int minutesOfDay) {
    return oeffi::isDailyOtaDue(localDayKey, minutesOfDay, OTA_DAILY_CHECK_MIN,
                                rtc.lastOtaDayKey);
}

void noteOtaCheck(int localDayKey) {
    if (localDayKey >= 0) {
        rtc.lastOtaDayKey = localDayKey;
    }
}

bool hasSyncedConfigSinceBoot() {
    return rtc.lastConfigSyncDayKey >= 0;
}

bool isConfigSyncDue(int localDayKey, int minutesOfDay) {
    return oeffi::isDailyOtaDue(localDayKey, minutesOfDay, OTA_DAILY_CHECK_MIN,
                                rtc.lastConfigSyncDayKey);
}

void noteConfigSync(int localDayKey) {
    if (localDayKey >= 0) {
        rtc.lastConfigSyncDayKey = localDayKey;
    } else if (rtc.lastConfigSyncDayKey < 0) {
        rtc.lastConfigSyncDayKey = 0;
    }
}

bool isConfigRetryDue() {
    if (rtc.configRetryAttempt == 0) {
        return true;
    }
    int64_t delayUs =
        static_cast<int64_t>(oeffi::configSyncBackoffSec(rtc.configRetryAttempt - 1)) *
        1000000LL;
    return rtc.configRetryElapsedUs >= delayUs;
}

void noteConfigRetryFailed() {
    rtc.configRetryAttempt++;
    rtc.configRetryElapsedUs = 0;
}

void resetConfigRetry() {
    rtc.configRetryAttempt = 0;
    rtc.configRetryElapsedUs = INT64_MAX;
}

bool isFullRefreshDue() {
    return rtc.fullRefreshElapsedUs >=
           static_cast<int64_t>(EINK_FULL_REFRESH_INTERVAL_US);
}

void noteFullRefresh() {
    rtc.fullRefreshElapsedUs = 0;
}

bool isHeartbeatDue() {
    return rtc.heartbeatElapsedUs >=
           static_cast<int64_t>(HEARTBEAT_INTERVAL_US);
}

void noteHeartbeatSent() {
    rtc.heartbeatElapsedUs = 0;
}

void noteHeartbeatFailure() {
    int64_t interval = static_cast<int64_t>(HEARTBEAT_INTERVAL_US);
    int64_t retry = static_cast<int64_t>(HEARTBEAT_RETRY_US);
    rtc.heartbeatElapsedUs = interval > retry ? interval - retry : 0;
}

uint64_t heartbeatRemainingUs() {
    int64_t interval = static_cast<int64_t>(HEARTBEAT_INTERVAL_US);
    if (rtc.heartbeatElapsedUs >= interval) {
        return 0;
    }
    return static_cast<uint64_t>(interval - rtc.heartbeatElapsedUs);
}

uint32_t bootCount() {
    return rtc.bootCount;
}

void markSleepRequest(uint64_t intervalUs) {
    int64_t awakeUs = esp_timer_get_time() - rtc.lastWakeUs;
    int64_t maxAwakeUs = static_cast<int64_t>(SETUP_PORTAL_MAX_MS) * 1000LL;
    rtc.lastAwakeUs = (awakeUs > 0 && awakeUs <= maxAwakeUs) ? awakeUs : 0;
    rtc.lastSleepUs = static_cast<int64_t>(intervalUs);
}

[[noreturn]] void sleepDeep(uint64_t intervalUs) {
    markSleepRequest(intervalUs);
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
