#pragma once

#include <Arduino.h>

namespace theft {

// Call when the configured home Wi-Fi could not be reached on a wake.
// Returns true exactly once, on the miss that arms stolen mode.
bool noteHomeMiss();

// Call when the configured home Wi-Fi connected successfully.
void clearHomeMisses();

// True once the home network has been missing for STOLEN_AFTER_MISSES
// consecutive wakes.
bool isStolenMode();

// One stolen-mode cycle: scans Wi-Fi (the scan doubles as the beacon
// payload), reconnects to the home network if it reappeared, otherwise tries
// open networks in RSSI order and POSTs the scan to HOMEBASE_URL/v1/beacon.
// Open networks that connect but can't reach the beacon are blacklisted for
// STOLEN_BLACKLIST_US. Returns true if the home connection was
// re-established — the caller then continues the normal wake cycle.
bool runCycle(const String& homeSsid, const String& homePass);

}  // namespace theft
