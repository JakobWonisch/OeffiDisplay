#include "display.h"

#include <Wire.h>
#include <cstdio>

Display::Display() : u8g2_(DISPLAY_ROTATION, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN) {}

void Display::begin() {
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN, I2C_FREQ_HZ);
    u8g2_.begin();
    u8g2_.enableUTF8Print();
    u8g2_.setContrast(255);
    u8g2_.setFont(u8g2_font_8x13_tf);
    showLines("Öffi Display", "v" FIRMWARE_VERSION);
}

void Display::showLines(const char* l0, const char* l1, const char* l2, const char* l3) {
    u8g2_.clearBuffer();
    u8g2_.setFont(u8g2_font_8x13_tf);
    // 4 lines x 16px height = 64px; baseline at 13, 29, 45, 61
    if (l0 && l0[0] != '\0') u8g2_.drawUTF8(0, 13, l0);
    if (l1 && l1[0] != '\0') u8g2_.drawUTF8(0, 29, l1);
    if (l2 && l2[0] != '\0') u8g2_.drawUTF8(0, 45, l2);
    if (l3 && l3[0] != '\0') u8g2_.drawUTF8(0, 61, l3);
    u8g2_.sendBuffer();
}

void Display::showFrame(const oeffi::DisplayFrame& frame) {
    if (frame.noDepartures) {
        showLines("No departures", "available");
        return;
    }
    const char* l0 = frame.slots[0].visible ? frame.slots[0].topLine.c_str() : "";
    const char* l1 = frame.slots[0].visible ? frame.slots[0].bottomLine.c_str() : "";
    const char* l2 = frame.slots[1].visible ? frame.slots[1].topLine.c_str() : "";
    const char* l3 = frame.slots[1].visible ? frame.slots[1].bottomLine.c_str() : "";
    showLines(l0, l1, l2, l3);
}

void Display::showWifiSetup(int secondsLeft, bool keepOpen) {
    char header[24];
    if (keepOpen || secondsLeft < 0) {
        std::snprintf(header, sizeof(header), "WIFI:");
    } else {
        std::snprintf(header, sizeof(header), "WIFI(%ds):", secondsLeft);
    }
    showLines(header, AP_SSID, "IP:", AP_IP_STR);
}

void Display::showOtaProgress(const char* targetVersion, int percent) {
    char pctLine[24];
    if (percent < 0) {
        std::snprintf(pctLine, sizeof(pctLine), "Herunterladen...");
    } else {
        std::snprintf(pctLine, sizeof(pctLine), "Fortschritt: %d%%", percent);
    }
    showLines("Firmware Update", targetVersion ? targetVersion : "", pctLine);
}

void Display::requestFullRefresh() {}

void Display::hibernate() {}
