#pragma once

#include <string>

#include "display.h"

namespace ota_updater {

struct OtaCheckResult {
    bool checked = false;
    bool upToDate = false;
    bool updated = false;
    bool handoff = false;
    std::string latestTag;
    std::string message;
};

// Marks the currently running OTA partition as valid so the bootloader cancels
// automatic rollback on subsequent reboots.
void markCurrentFirmwareValid();

// Checks GitHub Releases for a newer version of OTA_ASSET_NAME and flashes it
// over HTTPS if found. When rebootOnSuccess is true, reboots immediately after flashing.
OtaCheckResult checkAndApply(Display& display, bool rebootOnSuccess = true);

// Interactive OTA check for hotspot hand-off: syncs NTP, runs checkAndApply
// (rebooting on update), and shows the outcome on the display briefly when no
// update is applied. Assumes Wi-Fi STA is already connected.
OtaCheckResult runInteractiveCheck(Display& display);

}  // namespace ota_updater
