#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "oeffi_types.h"

namespace oeffi {

struct RemoteConfig {
    std::vector<StopConfig> stops;
    DisplayMode displayMode = DisplayMode::TwoLines;
    uint8_t displayRotation = 0;
    QuietTime quietTime;
    int fineRefreshSec = 30;
};

bool operator==(const DirectionFilter& a, const DirectionFilter& b);
bool operator!=(const DirectionFilter& a, const DirectionFilter& b);
bool operator==(const StopConfig& a, const StopConfig& b);
bool operator!=(const StopConfig& a, const StopConfig& b);
bool operator==(const QuietTime& a, const QuietTime& b);
bool operator!=(const QuietTime& a, const QuietTime& b);
bool operator==(const RemoteConfig& a, const RemoteConfig& b);
bool operator!=(const RemoteConfig& a, const RemoteConfig& b);

// Serializes a RemoteConfig to canonical JSON exchanged with /v1/config.
std::string remoteConfigToJson(const RemoteConfig& cfg);

// Parses /v1/config JSON into `out`, filling missing/invalid fields from
// `defaults` and clamping numeric fields to valid ranges. Returns false only
// when the input is not a valid JSON object.
bool remoteConfigFromJson(const std::string& json,
                          RemoteConfig& out,
                          const RemoteConfig& defaults);

// Formats 16 random bytes as an RFC 4122 UUIDv4 string (lowercase, 36 chars).
std::string formatUuidV4(const uint8_t bytes[16]);

// Formats `len` bytes as lowercase hex (2 * len chars).
std::string formatHexBytes(const uint8_t* bytes, size_t len);

// Validates canonical lowercase UUID string (xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx).
bool isValidUuid(const std::string& uuid);

// Derives the /v1/config?device=<uuid> URL from THEFT_BEACON_URL
// (e.g. "https://beacon.example.com/v1/beacon" ->
//       "https://beacon.example.com/v1/config?device=<uuid>").
// Returns empty string when beaconUrl or deviceUuid is empty/invalid.
std::string deriveConfigApiUrl(const std::string& beaconUrl,
                               const std::string& deviceUuid);

// Staggered backoff delay (in seconds) when resending local config until the
// server config matches local. attempt=0 -> 15s, 1 -> 30s, 2 -> 60s, 3 -> 120s,
// 4 -> 300s, 5 -> 600s, 6+ -> 1800s.
uint32_t configSyncBackoffSec(uint32_t attempt);

enum class ServerConfigFetchStatus {
    Ok,
    NotFound,
    Error,
};

enum class ConfigSyncDecision {
    NoOp,
    ApplyServerConfig,
    UploadLocalConfig,
    ClearDirty,
    RetryUploadWithBackoff,
};

// Pure conflict-resolution decision for a GET /v1/config result:
// - When localDirty is true (local edit wins):
//     * Server matches local -> ClearDirty (resume listening for server edits).
//     * Otherwise -> ignore server config and RetryUploadWithBackoff.
// - When localDirty is false:
//     * Server has no config (NotFound) -> UploadLocalConfig (initial registration).
//     * Server has a different config -> ApplyServerConfig.
//     * Server matches local or Error -> NoOp.
ConfigSyncDecision decideConfigSync(bool localDirty,
                                    const RemoteConfig& localCfg,
                                    ServerConfigFetchStatus status,
                                    const RemoteConfig* serverCfg);

}  // namespace oeffi
