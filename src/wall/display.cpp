#include "display.h"

#include <Wire.h>
#include <cstdio>
#include <utility>

#include "persistence.h"

namespace {

const u8g2_cb_t* rotationCb(uint8_t rotation) {
    switch (rotation & 3) {
        case 1:
            return U8G2_R1;
        case 2:
            return U8G2_R2;
        case 3:
            return U8G2_R3;
        default:
            return U8G2_R0;
    }
}

}  // namespace

Display::Display() : u8g2_(DISPLAY_ROTATION, U8X8_PIN_NONE, I2C_SCL_PIN, I2C_SDA_PIN) {}

void Display::begin(bool /*initial*/) {
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN, I2C_FREQ_HZ);
    u8g2_.begin();
    setRotation(persistence::loadDisplayRotation());
    u8g2_.enableUTF8Print();
    u8g2_.setContrast(255);
    u8g2_.setFont(u8g2_font_8x13_tf);
    showLines("Öffi Display", "v" FIRMWARE_VERSION);
}

void Display::setRotation(uint8_t rotation) {
    u8g2_.setDisplayRotation(rotationCb(rotation));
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

void Display::showFrame(const oeffi::DisplayFrame& frame, bool starLeft) {
    if (frame.noDepartures) {
        showLines("Keine", "Abfahrten");
        return;
    }
    std::string top[2];
    const char* lines[4] = {"", "", "", ""};
    for (int i = 0; i < 2; i++) {
        const auto& slot = frame.slots[i];
        if (!slot.visible) {
            continue;
        }
        top[i] = slot.topLine;
        // Departing-now marker wiggle: " *" <-> "* " — the first '*' swaps
        // with the space in front of it (also inside " * und x" pairs).
        if (starLeft && slot.departingNow) {
            size_t star = top[i].find('*');
            if (star != std::string::npos && star > 0 &&
                top[i][star - 1] == ' ') {
                std::swap(top[i][star - 1], top[i][star]);
            }
        }
        lines[i * 2] = top[i].c_str();
        lines[i * 2 + 1] = slot.bottomLine.c_str();
    }
    showLines(lines[0], lines[1], lines[2], lines[3]);
}

void Display::showWifiSetup(int secondsLeft, bool keepOpen) {
    char header[24];
    if (keepOpen || secondsLeft < 0) {
        std::snprintf(header, sizeof(header), "WIFI:");
    } else {
        std::snprintf(header, sizeof(header), "WIFI(%ds):", secondsLeft);
    }
    char ipLine[24];
    std::snprintf(ipLine, sizeof(ipLine), "IP: %s", AP_IP_STR);
    showLines(header, AP_SSID, ipLine, "v" FIRMWARE_VERSION);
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
