#pragma once

#include <Arduino.h>
#include <U8g2lib.h>

// Wall-powered variant: ESP32 (esp32dev) + SH1106 OLED over I2C.

// Hardware pins (ESP32 default I2C)
static constexpr uint8_t I2C_SDA_PIN = 21;
static constexpr uint8_t I2C_SCL_PIN = 22;
static constexpr uint32_t I2C_FREQ_HZ = 400000;

// Matches sh1106.py flip(True) which sets SEG_REMAP=0xA1 and SCAN_DIR=0xC8 (= U8G2_R0).
// Runtime-configurable via the admin page; this is the NVS default (0..3 -> 0/90/180/270 deg).
#define DISPLAY_ROTATION U8G2_R0
static constexpr uint8_t DEFAULT_DISPLAY_ROTATION = 0;

// Realtime polling cadence
static constexpr uint32_t REALTIME_INTERVAL_MS = 5000;

// Departing-now marker animation: the trailing '*' wiggles between
// " *" and "* " at this cadence.
static constexpr uint32_t DEPARTING_STAR_ANIM_MS = 1000;

// Auto-pull OTA settings (GitHub Releases)
static constexpr uint32_t OTA_INITIAL_DELAY_MS = 15000;
static constexpr uint32_t OTA_CHECK_INTERVAL_MS = 6UL * 60UL * 60UL * 1000UL;  // 6 hours
