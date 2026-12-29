#pragma once

namespace heartbeat {

// True when a real heartbeat endpoint is configured (not empty and not the
// config_battery.h placeholder beacon.example.com URL).
bool isConfigured();

// POSTs a lightweight liveness heartbeat to the theft-beacon backend
// (HEARTBEAT_URL if configured, otherwise derived from THEFT_BEACON_URL).
// Requires an active Wi-Fi connection. Returns true on HTTP 204.
bool send();

}  // namespace heartbeat
