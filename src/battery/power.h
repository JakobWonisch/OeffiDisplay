#pragma once

#include <Arduino.h>

namespace battery_power {

// RTC-persisted state surviving deep sleep.
struct RtcState {
    uint32_t magic;
    uint32_t bootCount;
    uint8_t wifiChannel;
    uint8_t wifiBssid[6];
    uint8_t wifiParamsValid;
    char markedFwVersion[16];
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

// True on every OTA_CHECK_EVERY_N_WAKES-th wake.
bool isOtaCheckDue();

// True on every EINK_FULL_REFRESH_EVERY_N_WAKES-th wake: time for a full
// e-ink refresh to clear accumulated partial-refresh ghosting.
bool isFullRefreshDue();

// RTC wake counter (bumped in begin(), survives deep sleep).
uint32_t bootCount();

// Enters deep sleep: wakes after intervalUs or when the reed switch
// closes. Never returns.
[[noreturn]] void sleepDeep(uint64_t intervalUs);

// Enters deep sleep for the regular WAKE_INTERVAL_US. Never returns.
[[noreturn]] void sleepUntilNextWake();

}  // namespace battery_power
