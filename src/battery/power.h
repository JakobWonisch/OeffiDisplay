#pragma once

#include <Arduino.h>
#include <vector>

#include "config.h"
#include "oeffi_types.h"

namespace battery_power {

// A departure cached for Wi-Fi-less display wakes: the countdown is kept as
// a remaining-time value decremented by the slept interval on every wake,
// so it does not depend on whether the uptime clock tracks deep sleep.
struct RtcDeparture {
    int64_t remainingUs;
    char line[8];
    char direction[24];
    char trip[12];
};

// RTC-persisted state surviving deep sleep.
struct RtcState {
    uint32_t magic;
    uint32_t bootCount;
    uint8_t wifiChannel;
    uint8_t wifiBssid[6];
    uint8_t wifiParamsValid;
    char markedFwVersion[16];
    int64_t lastWakeUs;
    int64_t lastSleepUs;    // last requested deep-sleep interval
    int64_t lastAwakeUs;    // awake duration of previous wake (for wall-clock heartbeat pacing)
    int64_t estClockUs;     // local clock estimate: us since midnight, -1 = unset
    int16_t estYear;        // local calendar date of estClockUs (0 = unset)
    uint8_t estMonth;
    uint8_t estDay;
    int64_t fullRefreshElapsedUs;  // us accumulated since the last full refresh
    int32_t lastOtaDayKey;         // localDayKey of last daily OTA check, -1 = none
    int32_t lastConfigSyncDayKey;  // localDayKey of last daily config sync, -1 = none
    int64_t configRetryElapsedUs;  // us accumulated since last dirty-config push failure
    uint32_t configRetryAttempt;   // consecutive dirty-config push failures
    int64_t fetchElapsedUs;        // us accumulated since the last fetch attempt
    int64_t heartbeatElapsedUs;    // us accumulated since the last heartbeat
    int16_t lastRefreshYear;       // local calendar date of last fetch (0 = unset)
    uint8_t lastRefreshMonth;
    uint8_t lastRefreshDay;
    int32_t lastRefreshSecOfDay;   // local seconds since midnight of last fetch, -1 = unset
    RtcDeparture departures[CACHED_DEPARTURES_MAX];
    uint8_t departureCount;
    uint32_t page;
    int32_t departureIndex;
};

// Initializes RTC state on cold boot and bumps the wake counter.
// Call once at the top of setup().
void begin();

bool isReedClosed();

// Connects to Wi-Fi: tries the RTC-cached BSSID/channel first (fast path,
// skips the scan), falls back to a normal connect, and re-caches the
// parameters on success.
bool connectWifi(const String& ssid, const String& password);

// Marks the running OTA partition valid once per firmware version
// (rollback protection). Call after Wi-Fi is connected.
void markFirmwareValidOnce();

// Wi-Fi fetch pacing: true on the first wake after boot and once intervalUs
// of slept time has accumulated since the last attempt. Call
// noteFetchAttempt() on every connect attempt so failures don't hammer Wi-Fi
// on every wake.
bool isFetchDue(uint64_t intervalUs);
void noteFetchAttempt();

// Departure cache in RTC memory. storeDepartures() records remaining time;
// begin() decrements it by the slept interval on every wake and
// loadDepartures() drops elapsed departures, recomputing whole minutes.
void storeDepartures(const std::vector<oeffi::Departure>& departures);
std::vector<oeffi::Departure> loadDepartures();

// Local wall-clock estimate carried through deep sleep. syncLocalClock()
// seeds it after an NTP sync; begin() advances it by the slept interval each
// wake so quiet time still works when POSIX time() loses track across deep
// sleep. estMinutesOfDay() returns -1 until the first successful sync.
void syncLocalClock(int year, int month, int day, int minutesOfDay, int seconds);
int estMinutesOfDay();
bool estLocalDateTime(int& year, int& month, int& day, int& hour, int& minute,
                      int& second);

// Local wall-clock timestamp of the last successful realtime departure fetch,
// persisted across deep sleep for the e-ink footer.
void recordRefreshTime(int year, int month, int day, int hour, int minute,
                       int second);
bool lastRefreshTime(int& year, int& month, int& day, int& hour, int& minute,
                     int& second);

// Row-display paging state surviving deep sleep (which page, and whether a
// row shows the next or the one-after-next departure).
void pagingState(uint32_t& page, int32_t& departureIndex);
void setPagingState(uint32_t page, int32_t departureIndex);

// True once per local calendar day at or after OTA_DAILY_CHECK_MIN (03:00).
// Call noteOtaCheck(localDayKey) when the daily check runs.
bool isOtaCheckDue(int localDayKey, int minutesOfDay);
void noteOtaCheck(int localDayKey);

// Remote config sync tracking across deep sleep:
// - hasSyncedConfigSinceBoot(): false on cold boot / post-OTA reboot until first sync.
// - isConfigSyncDue(localDayKey, minutesOfDay): daily check fallback for dev builds.
// - isConfigRetryDue(): staggered backoff gate for resending dirty local configs.
bool hasSyncedConfigSinceBoot();
bool isConfigSyncDue(int localDayKey, int minutesOfDay);
void noteConfigSync(int localDayKey);
bool isConfigRetryDue();
void noteConfigRetryFailed();
void resetConfigRetry();

// True once EINK_FULL_REFRESH_INTERVAL_US of slept time has accumulated
// since the last full e-ink refresh (clears partial-refresh ghosting). Call
// noteFullRefresh() when one was scheduled.
bool isFullRefreshDue();
void noteFullRefresh();

// Hourly liveness heartbeat pacing: true on the first wake after cold boot
// and once HEARTBEAT_INTERVAL_US of slept time has accumulated since the last
// successful heartbeat. heartbeatRemainingUs() returns 0 when due.
bool isHeartbeatDue();
void noteHeartbeatSent();
void noteHeartbeatFailure();
uint64_t heartbeatRemainingUs();

// RTC wake counter (bumped in begin(), survives deep sleep).
uint32_t bootCount();

// Records the requested interval in rtc.lastSleepUs without sleeping —
// used by the NO_SLEEP_TEST loop so begin() ticks countdowns correctly.
void markSleepRequest(uint64_t intervalUs);

// Enters deep sleep: wakes after intervalUs or when the reed switch
// closes. Records the requested interval in RTC memory so begin() can tick
// countdowns and the local-clock estimate by it. Never returns.
[[noreturn]] void sleepDeep(uint64_t intervalUs);

}  // namespace battery_power
