#pragma once

#include <Arduino.h>

// Battery variant: Seeed XIAO ESP32-C3 + e-ink display.
// Deep-sleeps between wake cycles; a reed switch on an RTC-capable GPIO
// wakes the device and triggers the Wi-Fi setup portal.

// Reed switch wired to GND on an RTC-capable pin (GPIO0-5 on ESP32-C3;
// GPIO3 = XIAO D1). A closed switch reads LOW and wakes from deep sleep.
// NOTE: must stay on GPIO0-5 for deep-sleep GPIO wakeup; keep it off SPI/e-ink pins.
static constexpr uint8_t REED_SWITCH_PIN = 3;
static constexpr int REED_CLOSED_LEVEL = 0;

// Wake cadence
static constexpr uint64_t WAKE_INTERVAL_US = 30ULL * 1000ULL * 1000ULL;  // 30 s

// Daily OTA check: every Nth wake (30 s * 2880 = 24 h). On failure the device
// just sleeps again; the next check happens one day later (N wakes on).
static constexpr uint32_t OTA_CHECK_EVERY_N_WAKES = 2880;
static constexpr uint32_t NTP_SYNC_TIMEOUT_MS = 10000;

// Wi-Fi connect budgets (dominant power draw). The first attempt uses the
// RTC-cached BSSID/channel and falls back to a full scan.
static constexpr uint32_t WIFI_FAST_TIMEOUT_MS = 8000;
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;

// Hard cap for the setup portal while a client is connected (battery protection).
static constexpr uint32_t SETUP_PORTAL_MAX_MS = 5UL * 60UL * 1000UL;
