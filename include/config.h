#pragma once

#include <Arduino.h>

#if defined(VARIANT_BATTERY)
#include "config_battery.h"
#elif defined(VARIANT_WALL)
#include "config_wall.h"
#else
#error "No variant selected: define VARIANT_WALL or VARIANT_BATTERY via build_flags"
#endif

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "0.0.0-dev"
#endif

#ifndef OTA_GITHUB_OWNER
#define OTA_GITHUB_OWNER "JakobWonisch"
#endif

#ifndef OTA_GITHUB_REPO
#define OTA_GITHUB_REPO "OeffiDisplay"
#endif

#ifndef OTA_ASSET_NAME
#define OTA_ASSET_NAME "firmware.bin"
#endif

// Access point & admin web server (shared)
static constexpr const char* AP_SSID = "Öffi Display";
static constexpr const char* AP_IP_STR = "192.168.0.1";
static constexpr uint16_t WEBSERVER_PORT = 80;
static constexpr uint32_t AP_UPTIME_AFTER_BOOT_MS = 90000;
static constexpr const char* MDNS_HOSTNAME = "oeffi";

// Realtime display settings (shared)
static constexpr size_t REALTIME_NUMBER_DEPARTURES = 2;
static constexpr size_t DISPLAY_CHARACTERS = 16;

static constexpr uint32_t HTTP_TIMEOUT_MS = 10000;
static constexpr uint32_t NTP_SYNC_TIMEOUT_MS = 10000;

// Daily scheduled OTA check in local time (minutes since midnight: 03:00).
static constexpr int OTA_DAILY_CHECK_MIN = 3 * 60;

// POSIX TZ rule for Europe/Vienna (CET + CEST auto-switch, last Sundays of
// March/October). Used for quiet-time evaluation and OTA TLS cert checks.
static constexpr const char* TZ_STRING = "CET-1CEST,M3.5.0,M10.5.0/3";

// Quiet-time defaults (minutes since midnight / minutes between checks).
// Persisted in NVS once saved from the admin page; these only seed a fresh device.
static constexpr int QUIET_START_DEFAULT_MIN = 60;   // 01:00
static constexpr int QUIET_END_DEFAULT_MIN = 300;    // 05:00
static constexpr int QUIET_INTERVAL_DEFAULT_MIN = 15;

// Adaptive battery refresh interval: 60 s while no upcoming departure is
// within 2 min, otherwise the admin-configurable fine interval (default 30 s).
static constexpr int COARSE_REFRESH_INTERVAL_SEC = 60;
static constexpr int FINE_REFRESH_DEFAULT_SEC = 30;
static constexpr int FINE_REFRESH_MIN_SEC = 5;
static constexpr int FINE_REFRESH_MAX_SEC = 60;
static constexpr int FINE_REFRESH_THRESHOLD_MIN = 2;

// Backend API endpoint + shared secret (used by stolen-mode beacons on the
// battery variant and by remote config sync on both variants). Override via
// build_flags / env_flags.py:
//   -DTHEFT_BEACON_URL=\"https://beacon.example.com/v1/beacon\"
//   -DTHEFT_BEACON_TOKEN=\"...\"
#ifndef THEFT_BEACON_URL
#define THEFT_BEACON_URL "https://beacon.example.com/v1/beacon"
#endif
#ifndef THEFT_BEACON_TOKEN
#define THEFT_BEACON_TOKEN ""
#endif
