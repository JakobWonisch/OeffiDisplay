#pragma once

#include <vector>

#include "oeffi_types.h"

namespace realtime_client {

// Fetches realtime departures directly from Wiener Linien's HTTPS API using a
// streaming ArduinoJson filter so no external proxy is needed.
bool fetchDepartures(
    const std::vector<oeffi::StopConfig>& stops,
    std::vector<oeffi::Departure>& outDepartures);

}  // namespace realtime_client
