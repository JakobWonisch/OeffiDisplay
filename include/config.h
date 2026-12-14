#pragma once

#include <Arduino.h>
#include <U8g2lib.h>

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "1.0.0"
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

// Hardware pins (ESP32 default I2C)
static constexpr uint8_t I2C_SDA_PIN = 21;
static constexpr uint8_t I2C_SCL_PIN = 22;
static constexpr uint32_t I2C_FREQ_HZ = 400000;

// Matches sh1106.py flip(True) which sets SEG_REMAP=0xA1 and SCAN_DIR=0xC8 (= U8G2_R0).
// Change to U8G2_R2 if your OLED module is mounted upside down.
#define DISPLAY_ROTATION U8G2_R0

// Access point & admin web server
static constexpr const char* AP_SSID = "Öffi Display";
static constexpr const char* AP_IP_STR = "192.168.0.1";
static constexpr uint16_t WEBSERVER_PORT = 80;
static constexpr uint32_t AP_UPTIME_AFTER_BOOT_MS = 90000;
static constexpr const char* MDNS_HOSTNAME = "oeffi";

// Realtime display settings
static constexpr uint32_t REALTIME_INTERVAL_MS = 5000;
static constexpr size_t REALTIME_NUMBER_DEPARTURES = 2;
static constexpr size_t DISPLAY_CHARACTERS = 16;

// Auto-pull OTA settings (GitHub Releases)
static constexpr uint32_t OTA_INITIAL_DELAY_MS = 15000;
static constexpr uint32_t OTA_CHECK_INTERVAL_MS = 6UL * 60UL * 60UL * 1000UL;  // 6 hours
static constexpr uint32_t HTTP_TIMEOUT_MS = 10000;
