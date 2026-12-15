#pragma once

#include <Arduino.h>

#include "config.h"
#include "oeffi_types.h"

#if defined(VARIANT_WALL)
#include <U8g2lib.h>
#endif

class Display {
  public:
    Display();

    void begin();
    void showLines(const char* l0, const char* l1 = "", const char* l2 = "", const char* l3 = "");
    void showFrame(const oeffi::DisplayFrame& frame);
    void showWifiSetup(int secondsLeft, bool keepOpen);
    void showOtaProgress(const char* targetVersion, int percent);

  private:
#if defined(VARIANT_WALL)
    U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2_;
#endif
    // Battery variant: e-ink driver member goes here (stub for now).
};
