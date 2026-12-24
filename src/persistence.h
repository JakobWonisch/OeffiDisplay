#pragma once

#include <Arduino.h>
#include <string>
#include <vector>

#include "oeffi_types.h"

namespace persistence {

std::vector<oeffi::StopConfig> loadStops();
std::string loadStopsJson();
void saveStops(const std::vector<oeffi::StopConfig>& stops);

bool loadWifiCredentials(String& outSsid, String& outPassword);
void saveWifiCredentials(const String& ssid, const String& password);

oeffi::DisplayMode loadDisplayMode();
void saveDisplayMode(oeffi::DisplayMode mode);

uint8_t loadDisplayRotation();
void saveDisplayRotation(uint8_t rotation);

oeffi::QuietTime loadQuietTime();
void saveQuietTime(const oeffi::QuietTime& quiet);

int loadFineRefreshSec();
void saveFineRefreshSec(int seconds);

bool loadAdminAuth(bool& outEnabled, String& outPassword);
void saveAdminAuth(bool enabled, const String& password);

}  // namespace persistence
