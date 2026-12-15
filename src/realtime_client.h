#pragma once

#include <string>
#include <vector>

#include "oeffi_types.h"

namespace realtime_client {

// Fetches realtime departures directly from Wiener Linien's HTTPS API using a
// streaming ArduinoJson filter so no external proxy is needed.
// On failure outError receives a short, displayable reason (e.g. "HTTP 500").
bool fetchDepartures(
    const std::vector<oeffi::StopConfig>& stops,
    std::vector<oeffi::Departure>& outDepartures,
    std::string* outError = nullptr);

}  // namespace realtime_client
