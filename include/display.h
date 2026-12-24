#pragma once

#include <Arduino.h>

#include "config.h"
#include "oeffi_types.h"

#if defined(VARIANT_WALL)
#include <U8g2lib.h>
#elif defined(VARIANT_BATTERY)
#include <GxEPD2_BW.h>
#include <U8g2_for_Adafruit_GFX.h>
#endif

class Display {
  public:
    Display();

    // `initial` distinguishes cold boot from deep-sleep wake; on the e-ink
    // variant a non-initial begin() resumes the panel without clearing the
    // retained image. Ignored on the OLED variant.
    void begin(bool initial = true);
    void setRotation(uint8_t rotation);
    void showLines(const char* l0, const char* l1 = "", const char* l2 = "", const char* l3 = "");
    // starLeft renders a departing-now marker as "* " instead of " *"
    // (animation phase; ignored on the e-ink variant).
    void showFrame(const oeffi::DisplayFrame& frame, bool starLeft = false);
    void showWifiSetup(int secondsLeft, bool keepOpen);
    void showOtaProgress(const char* targetVersion, int percent);

#if defined(VARIANT_BATTERY)
    // Shows the LAN setup portal info (mDNS hostname + LAN IP) when the
    // battery setup portal is served over the configured home Wi-Fi.
    void showLanSetup(const char* ipStr, int secondsLeft, bool keepOpen);

    // Renders up to EINK_SLOTS_PER_PAGE departure slots, each two text rows
    // (line + minutes on top, destination below), plus a small footer with
    // lastRefreshTime (bottom-left) and FIRMWARE_VERSION (bottom-right).
    // Only the field rectangles whose content changed since the last render
    // are partially refreshed; an unchanged screen is not touched.
    void showDepartureRows(const oeffi::DepartureRow* rows, size_t count,
                           const char* lastRefreshTime = nullptr);
#endif

    // Next render uses a full refresh instead of a partial one (e-ink
    // anti-ghosting maintenance). No-op on the OLED variant.
    void requestFullRefresh();

    // Powers the display down before deep sleep. No-op on the OLED variant.
    void hibernate();

  private:
#if defined(VARIANT_WALL)
    U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2_;
#elif defined(VARIANT_BATTERY)
    GxEPD2_BW<GxEPD2_154_D67, GxEPD2_154_D67::HEIGHT> eink_;
    U8G2_FOR_ADAFRUIT_GFX u8g2_;
    // False until the first render after (each) boot has re-synced the
    // panel's "previous" RAM with the on-screen image; the differential
    // partial waveform needs that RAM to match the real screen.
    bool previousSynced_ = false;

    void renderLines(bool partial, const char* l0, const char* l1, const char* l2,
                     const char* l3);
#endif
};
