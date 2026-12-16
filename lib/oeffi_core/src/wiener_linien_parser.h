#pragma once

#include <ArduinoJson.h>
#include <cstddef>
#include <string>
#include <vector>

#include "oeffi_types.h"

namespace oeffi {

// The monitor response already nests 10 levels down to departureTime, which
// is ArduinoJson's default limit — any deeper field would fail with TooDeep.
constexpr uint8_t WIENER_LINIEN_JSON_NESTING_LIMIT = 20;

// Builds an ArduinoJson filter that retains only the fields needed from
// Wiener Linien's /ogd_realtime/monitor response so large responses can be
// streamed directly over HTTPS without buffering in RAM.
JsonDocument makeWienerLinienFilter();

// Extracts matching departures from an already-filtered JsonDocument.
std::vector<Departure> extractDepartures(
    const JsonDocument& doc,
    const std::vector<StopConfig>& configuredStops,
    size_t maxDeparturesPerLine = 2);

// Convenience helper for parsing raw JSON strings (used in tests).
bool parseWienerLinienJson(
    const std::string& rawJson,
    const std::vector<StopConfig>& configuredStops,
    std::vector<Departure>& outDepartures,
    size_t maxDeparturesPerLine = 2);

}  // namespace oeffi
