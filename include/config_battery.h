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

// Wake cadence: short display ticks update the e-ink from the RTC-cached
// departures without Wi-Fi; a slower fetch interval rides on top, paced by
// wake count (independent of whether the uptime clock tracks deep sleep).
static constexpr uint64_t WAKE_INTERVAL_US = 5ULL * 1000ULL * 1000ULL;    // 5 s
static constexpr uint64_t FETCH_INTERVAL_US = 30ULL * 1000ULL * 1000ULL;  // 30 s
static constexpr uint32_t FETCH_EVERY_N_WAKES =
    static_cast<uint32_t>(FETCH_INTERVAL_US / WAKE_INTERVAL_US);

// Daily OTA check (24 h * 60 * 60 / 5 s). On failure the device just sleeps
// again; the next check happens one day later (N wakes on).
static constexpr uint32_t OTA_CHECK_EVERY_N_WAKES = 24U * 60U * 60U / 5U;
static constexpr uint32_t NTP_SYNC_TIMEOUT_MS = 10000;

// Departures are cached in RTC memory as absolute esp_timer deadlines so
// countdowns keep ticking and pages cycle without Wi-Fi between fetches.
static constexpr size_t CACHED_DEPARTURES_MAX = 16;
// Departure slots per page; each slot is two text rows
// (line + minutes on top, destination below).
static constexpr size_t EINK_SLOTS_PER_PAGE = 3;

// Wi-Fi connect budgets (dominant power draw). The first attempt uses the
// RTC-cached BSSID/channel and falls back to a full scan.
static constexpr uint32_t WIFI_FAST_TIMEOUT_MS = 8000;
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;

// Hard cap for the setup portal while a client is connected (battery protection).
static constexpr uint32_t SETUP_PORTAL_MAX_MS = 5UL * 60UL * 1000UL;

// E-ink: Waveshare 1.54" 200x200 b/w (SSD1681, GxEPD2_154_D67) over 4-wire SPI.
// XIAO C3 hardware SPI is SCK=D8(GPIO8), MOSI=D10(GPIO10); MISO(GPIO9) is unused.
// CS/DC sit on D7/D6 (GPIO20/21, UART0 pins — free because Serial runs over USB-CDC).
// RST=D5(GPIO7), BUSY=D4(GPIO6). Keep GPIO0-5 free for wake sources when
// changing these; note GPIO6/7 are the XIAO I2C pins if sensors are added later.
static constexpr uint8_t EINK_CS_PIN = 20;
static constexpr uint8_t EINK_DC_PIN = 21;
static constexpr uint8_t EINK_RST_PIN = 7;
static constexpr uint8_t EINK_BUSY_PIN = 6;
static constexpr uint8_t EINK_ROTATION = 1;

// Periodic full refresh clears partial-refresh ghosting (30 min * 60 / 5 s).
static constexpr uint32_t EINK_FULL_REFRESH_EVERY_N_WAKES = 30U * 60U / 5U;

// Anti-theft ("stolen mode"): if the configured home Wi-Fi is unreachable for
// STOLEN_AFTER_MISSES consecutive wakes, the device assumes it was taken. It
// then wakes every STOLEN_WAKE_INTERVAL_US, scans for networks and tries to
// POST the scan (BSSIDs + RSSI — enough for Wi-Fi geolocation lookups) to
// THEFT_BEACON_URL via the first usable open network. Open networks that give
// an IP but no working internet are blacklisted for STOLEN_BLACKLIST_US so the
// next wake tries a different one. The blacklist and miss counter live in RTC
// memory (survive deep sleep, not power loss — a power-cycled device simply
// re-enters stolen mode after the miss threshold).
static constexpr uint32_t STOLEN_AFTER_MISSES = 2;
static constexpr uint64_t STOLEN_WAKE_INTERVAL_US = 60ULL * 1000ULL * 1000ULL;  // 60 s
static constexpr int64_t STOLEN_BLACKLIST_US = 24LL * 60LL * 60LL * 1000LL * 1000LL;  // 24 h
static constexpr size_t STOLEN_BLACKLIST_MAX = 8;
static constexpr size_t STOLEN_PAYLOAD_MAX_NETWORKS = 25;
static constexpr uint32_t STOLEN_MAX_ATTEMPTS_PER_WAKE = 5;
static constexpr uint32_t STOLEN_SCAN_TIMEOUT_MS = 15000;
static constexpr uint32_t STOLEN_OPEN_WIFI_TIMEOUT_MS = 8000;
static constexpr uint32_t STOLEN_DHCP_TIMEOUT_MS = 5000;
static constexpr uint32_t STOLEN_BEACON_TIMEOUT_MS = 10000;

// Beacon endpoint + shared secret. Override via build_flags, e.g.
//   -DTHEFT_BEACON_URL=\"https://beacon.example.com/v1/beacon\"
//   -DTHEFT_BEACON_TOKEN=\"...\"
// (or put them in a platformio `extra_configs` ini kept out of git).
#ifndef THEFT_BEACON_URL
#define THEFT_BEACON_URL "https://beacon.example.com/v1/beacon"
#endif
#ifndef THEFT_BEACON_TOKEN
#define THEFT_BEACON_TOKEN ""
#endif
