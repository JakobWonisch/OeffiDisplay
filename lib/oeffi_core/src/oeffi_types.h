#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace oeffi {

struct DirectionFilter {
    std::string lineId;
    std::string directionId;
};

struct StopConfig {
    std::string stopId;
    std::vector<DirectionFilter> directions;
};

struct Departure {
    std::string line;
    std::string direction;
    std::string trip;
    int countdown = 0;
};

struct DisplaySlot {
    std::string topLine;
    std::string bottomLine;
    bool visible = false;
    // countdown reached 0; displays that can redraw animate the '*' marker
    bool departingNow = false;
};

struct DisplayFrame {
    DisplaySlot slots[2];
    bool noDepartures = false;
};

// One departure rendered as three independent fields (the e-ink draws
// line | destination | minutes in separate partial-refresh windows).
struct DepartureRow {
    std::string line;
    std::string destination;
    int countdown = 0;
    bool valid = false;
};

enum class DisplayMode {
    TwoLines,  // two different lines per page (default)
    OneLine,   // one line per page, showing its next two departures
};

DisplayMode displayModeFromString(const std::string& s);
std::string displayModeToString(DisplayMode mode);

// Stop query/JSON serialization & URL builder
std::vector<StopConfig> parseStopsQuery(const std::string& query);
std::string stopsToJson(const std::vector<StopConfig>& stops);
std::vector<StopConfig> stopsFromJson(const std::string& json);
std::string buildWienerLinienUrl(const std::vector<StopConfig>& stops);

// UTF-8 helpers (never split multi-byte characters like äöüß)
std::string utf8Truncate(const std::string& s, size_t maxChars);
size_t utf8Length(const std::string& s);

}  // namespace oeffi
