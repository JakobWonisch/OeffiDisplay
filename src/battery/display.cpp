#include "display.h"

#include <cstdio>

namespace {

// 4 text rows evenly spread over the 200x200 panel; a divider separates the
// two departure slots (rows 1-2 from 3-4).
constexpr int16_t TEXT_X = 4;
constexpr int16_t LINE_BASELINE[4] = {30, 78, 126, 174};
constexpr int16_t SLOT_DIVIDER_Y = 102;

}  // namespace

Display::Display()
    : eink_(GxEPD2_154_D67(EINK_CS_PIN, EINK_DC_PIN, EINK_RST_PIN, EINK_BUSY_PIN)) {}

void Display::begin() {
    eink_.init(115200);
    eink_.setRotation(EINK_ROTATION);
    u8g2_.begin(eink_);
    u8g2_.setFontMode(1);
    u8g2_.setFontDirection(0);
    u8g2_.setForegroundColor(GxEPD_BLACK);
    u8g2_.setBackgroundColor(GxEPD_WHITE);
    // 10x20px glyphs with umlauts: 16 chars * 10px = 160px, fits 200px wide.
    u8g2_.setFont(u8g2_font_10x20_tf);
    showLines("Öffi Display", "v" FIRMWARE_VERSION);
}

void Display::renderLines(bool partial, const char* l0, const char* l1, const char* l2,
                          const char* l3) {
    if (partial) {
        eink_.setPartialWindow(0, 0, eink_.width(), eink_.height());
    } else {
        eink_.setFullWindow();
    }
    eink_.firstPage();
    do {
        eink_.fillScreen(GxEPD_WHITE);
        eink_.drawFastHLine(TEXT_X, SLOT_DIVIDER_Y, eink_.width() - 2 * TEXT_X, GxEPD_BLACK);
        const char* lines[4] = {l0, l1, l2, l3};
        for (int i = 0; i < 4; i++) {
            if (lines[i] && lines[i][0] != '\0') {
                u8g2_.setCursor(TEXT_X, LINE_BASELINE[i]);
                u8g2_.print(lines[i]);
            }
        }
    } while (eink_.nextPage());
}

void Display::showLines(const char* l0, const char* l1, const char* l2, const char* l3) {
    bool full = fullRefreshNext_;
    fullRefreshNext_ = false;
    renderLines(!full, l0, l1, l2, l3);
}

void Display::showFrame(const oeffi::DisplayFrame& frame, bool /*starLeft*/) {
    if (frame.noDepartures) {
        showLines("No departures", "available");
        return;
    }
    const char* l0 = frame.slots[0].visible ? frame.slots[0].topLine.c_str() : "";
    const char* l1 = frame.slots[0].visible ? frame.slots[0].bottomLine.c_str() : "";
    const char* l2 = frame.slots[1].visible ? frame.slots[1].topLine.c_str() : "";
    const char* l3 = frame.slots[1].visible ? frame.slots[1].bottomLine.c_str() : "";
    bool full = fullRefreshNext_;
    fullRefreshNext_ = false;
    renderLines(!full, l0, l1, l2, l3);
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

void Display::requestFullRefresh() {
    fullRefreshNext_ = true;
}

void Display::hibernate() {
    eink_.hibernate();
}
