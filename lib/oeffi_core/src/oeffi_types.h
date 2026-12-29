#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace oeffi {

struct DirectionFilter {
    std::string lineId;
    std::string directionId;
    std::string rbl;  // optional platform stopId (RBL); empty = legacy DIVA match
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
// countdownNext is the departure after next for the same line (-1 = none);
// displays render the minutes field as e.g. "4 und 15" (a countdown <= 0
// renders as "*").
struct DepartureRow {
    std::string line;
    std::string destination;
    int countdown = 0;
    int countdownNext = -1;
    bool valid = false;
};

enum class DisplayMode {
    TwoLines,  // two different lines per page (default)
    OneLine,   // one line per page, showing its next two departures
    // Two lines per page like TwoLines, but each line shows both upcoming
    // departures at once ("4 und 15" — the e-ink row style).
    TwoLinesAllDepartures,
};

DisplayMode displayModeFromString(const std::string& s);
std::string displayModeToString(DisplayMode mode);

// Parses a screen rotation ("0".."3" or "90"/"180"/"270") into 0..3
// (0/90/180/270 deg). Invalid values return `fallback & 3`.
uint8_t parseDisplayRotation(const std::string& s, uint8_t fallback);

// Quiet time: a daily window during which the device only wakes/polls every
// intervalMin minutes instead of its normal cadence. Defaults: 01:00-05:00.
struct QuietTime {
    int startMin = 60;    // minutes since midnight
    int endMin = 300;     // minutes since midnight
    int intervalMin = 15;
};

// True when minutesOfDay falls inside [startMin, endMin). Wrap-around windows
// (start > end) span midnight. minutesOfDay < 0 (clock unsynced) and
// startMin == endMin (quiet time disabled) both return false.
bool isQuietTime(int minutesOfDay, int startMin, int endMin);

// True once per local calendar day once minutesOfDay reaches targetMin
// (e.g. 180 for 03:00) and we haven't checked on localDayKey yet.
// Returns false when the clock is unsynced (localDayKey < 0 or minutesOfDay < 0).
bool isDailyOtaDue(int localDayKey, int minutesOfDay, int targetMin,
                   int lastCheckedDayKey);

// Adaptive battery refresh interval: returns fineIntervalSec when any
// upcoming departure has countdown <= thresholdMin, else coarseIntervalSec.
int selectRefreshIntervalSec(const std::vector<Departure>& departures,
                             int coarseIntervalSec,
                             int fineIntervalSec,
                             int thresholdMin = 2);

// Stop query/JSON serialization & URL builder
std::vector<StopConfig> parseStopsQuery(const std::string& query);
std::string stopsToJson(const std::vector<StopConfig>& stops);
std::vector<StopConfig> stopsFromJson(const std::string& json);
std::string buildWienerLinienUrl(const std::vector<StopConfig>& stops);

// Derives the beacon and heartbeat endpoint URLs from HOMEBASE_URL (accepts
// either a base URL like "https://homebase.example.com" or a legacy
// ".../v1/beacon" URL). Returns empty if homebaseUrl is empty.
std::string deriveBeaconUrl(const std::string& homebaseUrl);
std::string deriveHeartbeatUrl(const std::string& homebaseUrl);

// UTF-8 helpers (never split multi-byte characters like äöüß)
std::string utf8Truncate(const std::string& s, size_t maxChars);
size_t utf8Length(const std::string& s);

}  // namespace oeffi
