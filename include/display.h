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

    void begin();
    void showLines(const char* l0, const char* l1 = "", const char* l2 = "", const char* l3 = "");
    // starLeft renders a departing-now marker as "* " instead of " *"
    // (animation phase; ignored on the e-ink variant).
    void showFrame(const oeffi::DisplayFrame& frame, bool starLeft = false);
    void showWifiSetup(int secondsLeft, bool keepOpen);
    void showOtaProgress(const char* targetVersion, int percent);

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
    bool fullRefreshNext_ = true;

    void renderLines(bool partial, const char* l0, const char* l1, const char* l2,
                     const char* l3);
#endif
};
