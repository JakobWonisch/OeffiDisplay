#pragma once

#include <Arduino.h>

namespace networking {

void startHotspot();
void stopHotspot();
void startWifiStation(const String& ssid, const String& password);
bool isWifiConnected();
void startMdns();

}  // namespace networking
