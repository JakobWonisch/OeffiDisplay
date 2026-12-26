#include "display.h"

#include <cstdio>
#include <cstring>
#include <driver/gpio.h>
#include <esp_attr.h>

#include "display_state.h"
#include "persistence.h"
#include "power.h"

namespace {

using Eink = GxEPD2_BW<GxEPD2_154_D67, GxEPD2_154_D67::HEIGHT>;

// Status/message screens (setup portal, errors): four rows spaced 1.5x the
// font height (30 px), the block centered on the panel.
constexpr int16_t TEXT_X = 4;
constexpr int16_t LINE_BASELINE[4] = {61, 91, 121, 151};

// Departure slots: EINK_SLOTS_PER_PAGE evenly spaced groups of two text
// rows (line + minutes on top, destination below). Line and destination get
// per-slot partial-refresh windows; all minutes cells share one x-range, so
// a single vertical strip repaints every minute change at once.
constexpr int16_t TOP_BASELINE[EINK_SLOTS_PER_PAGE] = {21, 88, 154};
constexpr int16_t BOTTOM_BASELINE[EINK_SLOTS_PER_PAGE] = {49, 116, 182};
constexpr int16_t LINE_X = 4;
constexpr int16_t DEST_X = 4;
constexpr int16_t MINUTES_RIGHT_X = 196;
// Left edge of the minutes strip; line text is truncated so it never
// reaches into the strip. The minutes field holds "4 und 15"-style text
// (up to ~13 glyphs at 10 px), so the strip spans the right ~2/3. The
// destination row keeps the full width: its field band shares no y-range
// with the minutes rows above it.
constexpr int16_t MINUTES_STRIP_X = 64;
constexpr int16_t FIELD_BAND_TOP_OFF = -18;  // field rect top = baseline - 18
constexpr int16_t FIELD_BAND_H = 27;
constexpr size_t LINE_CHARS = 6;
constexpr size_t DEST_CHARS = 19;

// Small 6px-cap footer strip below the third slot (y = 192..199): last
// realtime refresh timestamp bottom-left, firmware version bottom-right.
// Both y (192) and height (8) are multiples of 8 for SSD1681 alignment in
// EINK_ROTATION=1, keeping the strip disjoint from slot 2's destination band.
constexpr int16_t FOOTER_TOP_Y = 192;
constexpr int16_t FOOTER_H = 8;
constexpr int16_t FOOTER_BASELINE = 198;
constexpr int16_t FOOTER_LEFT_X = 4;
constexpr int16_t FOOTER_RIGHT_X = 196;

// Last-rendered field contents in RTC memory (survives deep sleep): a wake
// repaints only the field windows that actually changed. pendingFull arms
// the full-refresh waveform for the next render; slotsValid tracks whether
// rendered.slots still matches what is on the panel (status screens
// invalidate it).
constexpr uint32_t RENDERED_MAGIC = 0x0EFF1D18;
struct RenderedSlot {
    char line[16];
    char dest[24];
    char minutes[24];  // "4 und 15" and friends
};
RTC_DATA_ATTR struct {
    uint32_t magic;
    uint8_t pendingFull;
    uint8_t slotsValid;
    RenderedSlot slots[EINK_SLOTS_PER_PAGE];
    char footerLeft[24];
} rendered;

void ensureRenderedInit() {
    if (rendered.magic == RENDERED_MAGIC) {
        return;
    }
    std::memset(&rendered, 0, sizeof(rendered));
    rendered.magic = RENDERED_MAGIC;
    rendered.pendingFull = 1;  // first draw after cold boot = full refresh
}

void truncateInto(const std::string& s, size_t maxChars, char* out, size_t cap) {
    std::string t = oeffi::utf8Truncate(s, maxChars);
    std::strncpy(out, t.c_str(), cap - 1);
    out[cap - 1] = '\0';
}

// field: 0 = line, 1 = destination, 2 = minutes
void drawField(Eink& eink, U8G2_FOR_ADAFRUIT_GFX& u8g2, int field, int slot,
               const RenderedSlot* slots) {
    const char* s;
    int16_t x;
    int16_t baseline;
    if (field == 0) {
        s = slots[slot].line;
        x = LINE_X;
        baseline = TOP_BASELINE[slot];
    } else if (field == 1) {
        s = slots[slot].dest;
        x = DEST_X;
        baseline = BOTTOM_BASELINE[slot];
    } else {
        s = slots[slot].minutes;
        baseline = TOP_BASELINE[slot];
        x = static_cast<int16_t>(MINUTES_RIGHT_X - u8g2.getUTF8Width(s));
    }
    if (s[0] == '\0') {
        return;
    }
    u8g2.setCursor(x, baseline);
    u8g2.print(s);
}

void drawAllFields(Eink& eink, U8G2_FOR_ADAFRUIT_GFX& u8g2,
                   const RenderedSlot* slots) {
    for (int s = 0; s < EINK_SLOTS_PER_PAGE; s++) {
        drawField(eink, u8g2, 0, s, slots);
        drawField(eink, u8g2, 1, s, slots);
        drawField(eink, u8g2, 2, s, slots);
    }
}

void formatLastRefreshTime(char* out, size_t cap) {
    out[0] = '\0';
    int year, mon, day, h, m, s;
    if (battery_power::lastRefreshTime(year, mon, day, h, m, s)) {
        std::snprintf(out, cap, "%04d-%02d-%02d %02d:%02d:%02d",
                      year, mon, day, h, m, s);
    }
}

void drawFooter(U8G2_FOR_ADAFRUIT_GFX& u8g2, const char* timestamp,
                bool drawRight) {
    u8g2.setFont(u8g2_font_5x7_tr);
    if (timestamp && timestamp[0] != '\0') {
        u8g2.setCursor(FOOTER_LEFT_X, FOOTER_BASELINE);
        u8g2.print(timestamp);
    }
    if (drawRight) {
        const char* ver = "v" FIRMWARE_VERSION;
        int16_t x = static_cast<int16_t>(FOOTER_RIGHT_X - u8g2.getUTF8Width(ver));
        u8g2.setCursor(x, FOOTER_BASELINE);
        u8g2.print(ver);
    }
    u8g2.setFont(u8g2_font_10x20_tf);
}

// fullRefresh=false still uses a partial waveform over the whole panel
// (cheap repaint when almost everything changed); true uses the full
// refresh waveform for anti-ghosting maintenance.
void refreshAll(Eink& eink, U8G2_FOR_ADAFRUIT_GFX& u8g2,
                const RenderedSlot* slots, const char* footerLeft,
                bool fullRefresh) {
    if (fullRefresh) {
        eink.setFullWindow();
    } else {
        eink.setPartialWindow(0, 0, eink.width(), eink.height());
    }
    eink.firstPage();
    do {
        eink.fillScreen(GxEPD_WHITE);
        drawAllFields(eink, u8g2, slots);
        drawFooter(u8g2, footerLeft, true);
    } while (eink.nextPage());
}

// One vertical strip repaints all minute changes. Destination text and the
// footer extend into the strip's x-range, so both are redrawn too — the
// window clips them to the portion that lives inside the strip, keeping the
// bottom-right version visible across minutes refreshes.
void refreshMinutesStrip(Eink& eink, U8G2_FOR_ADAFRUIT_GFX& u8g2,
                         const RenderedSlot* slots, const char* footerLeft) {
    eink.setPartialWindow(MINUTES_STRIP_X, 0, eink.width() - MINUTES_STRIP_X,
                          eink.height());
    eink.firstPage();
    do {
        eink.fillScreen(GxEPD_WHITE);
        for (int s = 0; s < EINK_SLOTS_PER_PAGE; s++) {
            drawField(eink, u8g2, 2, s, slots);
            drawField(eink, u8g2, 1, s, slots);
        }
        drawFooter(u8g2, footerLeft, true);
    } while (eink.nextPage());
}

void refreshFooter(Eink& eink, U8G2_FOR_ADAFRUIT_GFX& u8g2,
                   const char* footerLeft) {
    eink.setPartialWindow(0, FOOTER_TOP_Y, eink.width(), FOOTER_H);
    eink.firstPage();
    do {
        eink.fillScreen(GxEPD_WHITE);
        drawFooter(u8g2, footerLeft, true);
    } while (eink.nextPage());
}

// field: 0 = line (top band, left of the minutes strip), 1 = destination
// (bottom band, full width). Minutes use the strip instead.
void refreshFieldRect(Eink& eink, U8G2_FOR_ADAFRUIT_GFX& u8g2, int field,
                    int slot, const RenderedSlot* slots) {
    int16_t baseline = field == 0 ? TOP_BASELINE[slot] : BOTTOM_BASELINE[slot];
    int16_t w = field == 0 ? MINUTES_STRIP_X : eink.width();
    eink.setPartialWindow(0, baseline + FIELD_BAND_TOP_OFF, w, FIELD_BAND_H);
    eink.firstPage();
    do {
        eink.fillScreen(GxEPD_WHITE);
        drawField(eink, u8g2, field, slot, slots);
    } while (eink.nextPage());
}

// Bus pins held through deep sleep (set by hibernate()). BUSY is the panel's
// own output and stays un-held.
constexpr int8_t HELD_PINS[] = {EINK_CS_PIN, EINK_DC_PIN, EINK_RST_PIN,
                                EINK_SCK_PIN, EINK_MOSI_PIN};

}  // namespace

Display::Display()
    : eink_(GxEPD2_154_D67(EINK_CS_PIN, EINK_DC_PIN, EINK_RST_PIN, EINK_BUSY_PIN)) {}

void Display::begin(bool initial) {
    // Release any pad holds left over from deep-sleep pin retention before
    // the driver reconfigures them.
    gpio_deep_sleep_hold_dis();
    for (int8_t p : HELD_PINS) {
        gpio_hold_dis(static_cast<gpio_num_t>(p));
    }
    // initial=false resumes after hibernate(): the panel's RAM and the image
    // on screen survived deep sleep, so nothing is cleared or redrawn.
    eink_.init(115200, initial);
    eink_.setRotation(persistence::loadDisplayRotation() & 3);
    u8g2_.begin(eink_);
    u8g2_.setFontMode(1);
    u8g2_.setFontDirection(0);
    u8g2_.setForegroundColor(GxEPD_BLACK);
    u8g2_.setBackgroundColor(GxEPD_WHITE);
    // 10x20px glyphs with umlauts: 20 chars * 10px = 200px wide.
    u8g2_.setFont(u8g2_font_10x20_tf);
    ensureRenderedInit();
    if (initial) {
        showLines("Öffi Display", "v" FIRMWARE_VERSION);
    }
}

void Display::setRotation(uint8_t rotation) {
    uint8_t r = rotation & 3;
    if (eink_.getRotation() != r) {
        eink_.setRotation(r);
        ensureRenderedInit();
        rendered.pendingFull = 1;
        rendered.slotsValid = 0;
    }
}

void Display::renderLines(bool partial, const char* l0, const char* l1,
                          const char* l2, const char* l3) {
    if (rendered.pendingFull) {
        rendered.pendingFull = 0;
        partial = false;
    }
    // First render after a deep-sleep wake: status screens can't be rebuilt
    // for a previous-RAM re-sync, so force a full refresh — it re-syncs both
    // RAM buffers as a side effect.
    if (!previousSynced_) {
        previousSynced_ = true;
        partial = false;
    }
    if (partial) {
        eink_.setPartialWindow(0, 0, eink_.width(), eink_.height());
    } else {
        eink_.setFullWindow();
    }
    char footerLeft[sizeof(rendered.footerLeft)];
    formatLastRefreshTime(footerLeft, sizeof(footerLeft));
    eink_.firstPage();
    do {
        eink_.fillScreen(GxEPD_WHITE);
        const char* lines[4] = {l0, l1, l2, l3};
        for (int i = 0; i < 4; i++) {
            if (lines[i] && lines[i][0] != '\0') {
                u8g2_.setCursor(TEXT_X, LINE_BASELINE[i]);
                u8g2_.print(lines[i]);
            }
        }
        drawFooter(u8g2_, footerLeft, true);
    } while (eink_.nextPage());
    // The departure slots no longer match the screen.
    rendered.slotsValid = 0;
}

void Display::showLines(const char* l0, const char* l1, const char* l2,
                        const char* l3) {
    renderLines(true, l0, l1, l2, l3);
}

void Display::showFrame(const oeffi::DisplayFrame& frame, bool /*starLeft*/) {
    if (frame.noDepartures) {
        showLines("Keine", "Abfahrten");
        return;
    }
    const char* l0 = frame.slots[0].visible ? frame.slots[0].topLine.c_str() : "";
    const char* l1 = frame.slots[0].visible ? frame.slots[0].bottomLine.c_str() : "";
    const char* l2 = frame.slots[1].visible ? frame.slots[1].topLine.c_str() : "";
    const char* l3 = frame.slots[1].visible ? frame.slots[1].bottomLine.c_str() : "";
    renderLines(true, l0, l1, l2, l3);
}

void Display::showDepartureRows(const oeffi::DepartureRow* rows, size_t count,
                                const char* lastRefreshTime) {
    ensureRenderedInit();
    RenderedSlot next[EINK_SLOTS_PER_PAGE] = {};
    for (size_t i = 0; i < EINK_SLOTS_PER_PAGE; i++) {
        if (i >= count || !rows[i].valid) {
            continue;
        }
        truncateInto(rows[i].line, LINE_CHARS, next[i].line, sizeof(next[i].line));
        truncateInto(rows[i].destination, DEST_CHARS, next[i].dest,
                     sizeof(next[i].dest));
        std::string mins = oeffi::formatDepartureRowMinutes(
            rows[i].countdown, rows[i].countdownNext);
        std::strncpy(next[i].minutes, mins.c_str(), sizeof(next[i].minutes) - 1);
        next[i].minutes[sizeof(next[i].minutes) - 1] = '\0';
    }

    char nextFooterLeft[sizeof(rendered.footerLeft)] = "";
    if (lastRefreshTime) {
        std::strncpy(nextFooterLeft, lastRefreshTime, sizeof(nextFooterLeft) - 1);
        nextFooterLeft[sizeof(nextFooterLeft) - 1] = '\0';
    } else {
        formatLastRefreshTime(nextFooterLeft, sizeof(nextFooterLeft));
    }

    bool lineDirty[EINK_SLOTS_PER_PAGE];
    bool destDirty[EINK_SLOTS_PER_PAGE];
    bool minutesDirty = !rendered.slotsValid;
    bool footerDirty = !rendered.slotsValid ||
                       std::strcmp(nextFooterLeft, rendered.footerLeft) != 0;
    int windows = 0;
    for (int i = 0; i < EINK_SLOTS_PER_PAGE; i++) {
        lineDirty[i] = !rendered.slotsValid ||
                       std::strcmp(next[i].line, rendered.slots[i].line) != 0;
        destDirty[i] = !rendered.slotsValid ||
                       std::strcmp(next[i].dest, rendered.slots[i].dest) != 0;
        if (std::strcmp(next[i].minutes, rendered.slots[i].minutes) != 0) {
            minutesDirty = true;
        }
        windows += (lineDirty[i] ? 1 : 0) + (destDirty[i] ? 1 : 0);
    }
    if (minutesDirty) {
        windows++;
    }
    if (footerDirty) {
        windows++;
    }

    Serial.printf("[disp] dirty: min=%d line=%d%d%d dest=%d%d%d foot=%d windows=%d\n",
                  minutesDirty ? 1 : 0, lineDirty[0] ? 1 : 0, lineDirty[1] ? 1 : 0,
                  lineDirty[2] ? 1 : 0, destDirty[0] ? 1 : 0, destDirty[1] ? 1 : 0,
                  destDirty[2] ? 1 : 0, footerDirty ? 1 : 0, windows);

    // First render after a deep-sleep wake: the panel's "previous" RAM
    // (0x26, used by the differential partial waveform) may not have
    // survived deep sleep + reset, so re-sync it with the frame that is
    // actually on screen — a plain RAM write, no waveform. When the screen
    // shows a status message we can't rebuild it, so force a full refresh.
    if (!previousSynced_) {
        previousSynced_ = true;
        if (rendered.slotsValid) {
            eink_.setPartialWindow(0, 0, eink_.width(), eink_.height());
            eink_.firstPage();
            do {
                eink_.fillScreen(GxEPD_WHITE);
                drawAllFields(eink_, u8g2_, rendered.slots);
                drawFooter(u8g2_, rendered.footerLeft, true);
            } while (eink_.nextPageToPrevious());
        } else {
            rendered.pendingFull = 1;
        }
    }

    if (rendered.pendingFull) {
        rendered.pendingFull = 0;
        refreshAll(eink_, u8g2_, next, nextFooterLeft, true);
    } else if (windows >= 4) {
        // Nearly everything changed: one whole-area partial window beats
        // many small ones (still the fast, flicker-free waveform).
        refreshAll(eink_, u8g2_, next, nextFooterLeft, false);
    } else {
        if (minutesDirty) {
            refreshMinutesStrip(eink_, u8g2_, next, nextFooterLeft);
        }
        for (int i = 0; i < EINK_SLOTS_PER_PAGE; i++) {
            if (lineDirty[i]) {
                refreshFieldRect(eink_, u8g2_, 0, i, next);
            }
            if (destDirty[i]) {
                refreshFieldRect(eink_, u8g2_, 1, i, next);
            }
        }
        if (footerDirty) {
            refreshFooter(eink_, u8g2_, nextFooterLeft);
        }
    }

    std::memcpy(rendered.slots, next, sizeof(next));
    std::memcpy(rendered.footerLeft, nextFooterLeft, sizeof(nextFooterLeft));
    rendered.slotsValid = 1;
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

void Display::showLanSetup(const char* ipStr, int secondsLeft, bool keepOpen) {
    char header[24];
    if (keepOpen || secondsLeft < 0) {
        std::snprintf(header, sizeof(header), "Setup:");
    } else {
        std::snprintf(header, sizeof(header), "Setup(%ds):", secondsLeft);
    }
    char hostLine[24];
    std::snprintf(hostLine, sizeof(hostLine), "%s.local", MDNS_HOSTNAME);
    char ipLine[24];
    std::snprintf(ipLine, sizeof(ipLine), "IP: %s", ipStr ? ipStr : "");
    showLines(header, hostLine, ipLine, "v" FIRMWARE_VERSION);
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
    ensureRenderedInit();
    rendered.pendingFull = 1;
}

void Display::hibernate() {
    eink_.hibernate();
    // The MCU releases its pads during deep sleep, leaving the panel's bus
    // floating: a glitching RST can bounce the panel out of deep-sleep mode
    // and floating CS/SCK/MOSI then get clocked in as garbage, corrupting
    // the RAM the differential partial waveform depends on. Drive bus-idle
    // levels (CS + RST high, DC/SCK/MOSI low) and hold them through sleep.
    for (int8_t p : HELD_PINS) {
        pinMode(p, OUTPUT);
        digitalWrite(p, p == EINK_CS_PIN || p == EINK_RST_PIN ? HIGH : LOW);
        gpio_hold_en(static_cast<gpio_num_t>(p));
    }
    gpio_deep_sleep_hold_en();
}
