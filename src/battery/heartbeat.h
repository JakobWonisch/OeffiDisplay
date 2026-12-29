#pragma once

namespace heartbeat {

// POSTs a lightweight liveness heartbeat to the theft-beacon backend
// (HEARTBEAT_URL if configured, otherwise derived from THEFT_BEACON_URL).
// Requires an active Wi-Fi connection. Returns true on HTTP 204.
bool send();

}  // namespace heartbeat
