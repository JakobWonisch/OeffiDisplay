#pragma once

#include <Arduino.h>
#include <U8g2lib.h>

#include "config.h"
#include "oeffi_types.h"

class Display {
  public:
    Display();

    void begin();
    void showLines(const char* l0, const char* l1 = "", const char* l2 = "", const char* l3 = "");
    void showFrame(const oeffi::DisplayFrame& frame);
    void showWifiSetup(int secondsLeft, bool keepOpen);
    void showOtaProgress(const char* targetVersion, int percent);

  private:
    U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2_;
};
