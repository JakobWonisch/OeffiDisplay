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
    uint32_t wakesSinceFetch;
    uint32_t lastOtaBoot;
    uint32_t lastFullRefreshBoot;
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

// Wi-Fi fetch pacing: true on the first wake after boot and then every
// FETCH_EVERY_N_WAKES wakes. Call noteFetchAttempt() on every connect
// attempt so failures don't hammer Wi-Fi on every 5 s wake.
bool isFetchDue();
void noteFetchAttempt();

// Departure cache in RTC memory. storeDepartures() records remaining time;
// begin() decrements it by the slept interval on every wake and
// loadDepartures() drops elapsed departures, recomputing whole minutes.
void storeDepartures(const std::vector<oeffi::Departure>& departures);
std::vector<oeffi::Departure> loadDepartures();
bool hasDepartures();

// Row-display paging state surviving deep sleep (which page, and whether a
// row shows the next or the one-after-next departure).
void pagingState(uint32_t& page, int32_t& departureIndex);
void setPagingState(uint32_t page, int32_t departureIndex);

// True every OTA_CHECK_EVERY_N_WAKES-th wake. Call noteOtaCheck() when a
// check runs.
bool isOtaCheckDue();
void noteOtaCheck();

// True every EINK_FULL_REFRESH_EVERY_N_WAKES-th wake: time for a full e-ink
// refresh to clear accumulated partial-refresh ghosting. Call
// noteFullRefresh() when one was scheduled.
bool isFullRefreshDue();
void noteFullRefresh();

// RTC wake counter (bumped in begin(), survives deep sleep).
uint32_t bootCount();

// Enters deep sleep: wakes after intervalUs or when the reed switch
// closes. Never returns.
[[noreturn]] void sleepDeep(uint64_t intervalUs);

// Enters deep sleep for the regular WAKE_INTERVAL_US. Never returns.
[[noreturn]] void sleepUntilNextWake();

}  // namespace battery_power
