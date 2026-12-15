#include "display.h"

#include <cstdio>

// TODO: replace with a real e-ink driver (e.g. GxEPD2 over SPI). Until the
// panel is chosen, all output goes to Serial so the wake cycle can be
// developed and tested without hardware.

Display::Display() = default;

void Display::begin() {
    Serial.println("[display] begin (stub)");
    showLines("Öffi Display", "v" FIRMWARE_VERSION);
}

void Display::showLines(const char* l0, const char* l1, const char* l2, const char* l3) {
    Serial.printf("[display] %s | %s | %s | %s\n", l0 ? l0 : "", l1 ? l1 : "",
                  l2 ? l2 : "", l3 ? l3 : "");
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
