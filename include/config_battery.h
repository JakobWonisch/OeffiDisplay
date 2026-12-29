#pragma once

#include <Arduino.h>

// Battery variant: Seeed XIAO ESP32-C3 + e-ink display.
// Deep-sleeps between wake cycles; a reed switch on an RTC-capable GPIO
// wakes the device and triggers the Wi-Fi setup portal.

// Variant identifier exposed by the admin API (/ota/status) so the config
// page can hide controls this variant does not support.
static constexpr const char* VARIANT_NAME = "battery";

// Reed switch wired to GND on an RTC-capable pin (GPIO0-5 on ESP32-C3;
// GPIO3 = XIAO D1). A closed switch reads LOW and wakes from deep sleep.
// NOTE: must stay on GPIO0-5 for deep-sleep GPIO wakeup; keep it off SPI/e-ink pins.
static constexpr uint8_t REED_SWITCH_PIN = 3;
static constexpr int REED_CLOSED_LEVEL = 0;

// Wake cadence: short display ticks update the e-ink from the RTC-cached
// departures without Wi-Fi; a slower adaptive fetch interval rides on top
// (COARSE_REFRESH_INTERVAL_SEC vs configurable fine refresh interval in
// config.h), tracked by accumulated slept time in RTC memory.
static constexpr uint64_t WAKE_INTERVAL_US = 15ULL * 1000ULL * 1000ULL;   // 15 s

// With zero departures to cycle there is nothing to repaint, so wakes drop
// to this slower interval until a fetch finds something again.
static constexpr uint64_t IDLE_WAKE_INTERVAL_US = 60ULL * 1000ULL * 1000ULL;  // 60 s

// Shorter NTP budget on regular fetch wakes (quiet time & daily 03:00 OTA
// need a valid wall clock).
static constexpr uint32_t TIME_SYNC_TIMEOUT_MS = 1500;

// Departures are cached in RTC memory as remaining-time values decremented
// by the slept interval on each wake, so countdowns keep ticking and pages
// cycle without Wi-Fi between fetches.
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
static constexpr uint8_t EINK_SCK_PIN = 8;
static constexpr uint8_t EINK_MOSI_PIN = 10;
static constexpr uint8_t EINK_ROTATION = 1;
static constexpr uint8_t DEFAULT_DISPLAY_ROTATION = EINK_ROTATION;

// Periodic full refresh clears partial-refresh ghosting. Time-based: the
// slept interval accumulates in RTC memory, so quiet/idle wakes count too.
static constexpr uint64_t EINK_FULL_REFRESH_INTERVAL_US =
    10ULL * 60ULL * 1000ULL * 1000ULL;  // 10 min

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

// Homebase backend base URL + shared bearer token (used for both stolen-mode
// beacons at /v1/beacon and hourly heartbeats at /v1/heartbeat). Override via
// build_flags or env vars, e.g.
//   -DHOMEBASE_URL=\"https://homebase.example.com\"
//   -DHOMEBASE_TOKEN=\"...\"
// Legacy THEFT_BEACON_URL / THEFT_BEACON_TOKEN defines remain supported as
// fallbacks.
#ifndef HOMEBASE_URL
#ifdef THEFT_BEACON_URL
#define HOMEBASE_URL THEFT_BEACON_URL
#define HOMEBASE_URL_FROM_LEGACY_BEACON 1
#else
#define HOMEBASE_URL "https://homebase.example.com"
#endif
#endif
#ifndef HOMEBASE_TOKEN
#ifdef THEFT_BEACON_TOKEN
#define HOMEBASE_TOKEN THEFT_BEACON_TOKEN
#else
#define HOMEBASE_TOKEN ""
#endif
#endif

// Hourly liveness heartbeat sent to HOMEBASE_URL/v1/heartbeat so the server
// can track battery life and alert when the display goes offline.
static constexpr uint64_t HEARTBEAT_INTERVAL_US =
    60ULL * 60ULL * 1000ULL * 1000ULL;  // 1 h
static constexpr uint64_t HEARTBEAT_RETRY_US =
    5ULL * 60ULL * 1000ULL * 1000ULL;   // 5 min backoff after a failed send
static constexpr uint32_t HEARTBEAT_TIMEOUT_MS = 5000;
#ifndef HEARTBEAT_URL
#define HEARTBEAT_URL ""
#endif
