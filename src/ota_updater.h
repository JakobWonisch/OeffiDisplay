#pragma once

#include <string>

#include "display.h"

namespace ota_updater {

struct OtaCheckResult {
    bool checked = false;
    bool updated = false;
    std::string latestTag;
    std::string message;
};

// Marks the currently running OTA partition as valid so the bootloader cancels
// automatic rollback on subsequent reboots.
void markCurrentFirmwareValid();

// Checks GitHub Releases for a newer version of OTA_ASSET_NAME and flashes it
// over HTTPS if found. When rebootOnSuccess is true, reboots immediately after flashing.
OtaCheckResult checkAndApply(Display& display, bool rebootOnSuccess = true);

}  // namespace ota_updater
