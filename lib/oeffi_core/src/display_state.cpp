#include "display_state.h"

#include <algorithm>
#include <set>

namespace oeffi {

namespace {

// Distinct "line|trip" keys, sorted.
std::vector<std::string> sortedLineKeys(const std::vector<Departure>& departures) {
    std::set<std::string> lineKeySet;
    for (const auto& d : departures) {
        lineKeySet.insert(d.line + "|" + d.trip);
    }
    return std::vector<std::string>(lineKeySet.begin(), lineKeySet.end());
}

// Departures of one "line|trip" key sorted by countdown.
std::vector<const Departure*> matchingDepartures(
    const std::vector<Departure>& departures, const std::string& key) {
    auto sep = key.find('|');
    std::string line = key.substr(0, sep);
    std::string trip = (sep != std::string::npos) ? key.substr(sep + 1) : "";

    std::vector<const Departure*> matching;
    for (const auto& d : departures) {
        if (d.line == line && d.trip == trip) {
            matching.push_back(&d);
        }
    }
    std::sort(matching.begin(), matching.end(),
              [](const Departure* a, const Departure* b) {
                  return a->countdown < b->countdown;
              });
    return matching;
}

// Shared slot layout: truncated line left, right-aligned countdown text,
// destination on the bottom row.
DisplaySlot makeSlot(const std::string& line, const std::string& direction,
                     const std::string& countdownStr, bool departingNow,
                     size_t displayChars) {
    DisplaySlot slot;
    slot.visible = true;
    slot.departingNow = departingNow;

    size_t cdLen = countdownStr.size();
    std::string lineTrunc =
        cdLen < displayChars ? utf8Truncate(line, displayChars - cdLen) : "";
    size_t lineLen = utf8Length(lineTrunc);
    size_t pad = (lineLen + cdLen < displayChars) ? (displayChars - lineLen - cdLen) : 0;

    slot.topLine = lineTrunc + std::string(pad, ' ') + countdownStr;
    slot.bottomLine = utf8Truncate(direction, displayChars);
    return slot;
}

// "4 und 15"-style countdown text: the next departure plus the one after
// (-1 = none), a countdown <= 0 renders as "*" (e-ink row style). The
// departing-now marker is " *" like formatDeparture, keeping a spare column
// in front of the '*' so displays can wiggle it in place.
std::string countdownPairText(int countdown, int countdownNext) {
    std::string s = countdown <= 0 ? " *" : std::to_string(countdown);
    if (countdownNext >= 0) {
        s += " und ";
        s += countdownNext <= 0 ? "*" : std::to_string(countdownNext);
    }
    return s;
}

}  // namespace

DisplayMode displayModeFromString(const std::string& s) {
    if (s == "one_line") {
        return DisplayMode::OneLine;
    }
    if (s == "two_lines_all") {
        return DisplayMode::TwoLinesAllDepartures;
    }
    return DisplayMode::TwoLines;
}

std::string displayModeToString(DisplayMode mode) {
    switch (mode) {
        case DisplayMode::OneLine:
            return "one_line";
        case DisplayMode::TwoLinesAllDepartures:
            return "two_lines_all";
        case DisplayMode::TwoLines:
        default:
            return "two_lines";
    }
}

uint8_t parseDisplayRotation(const std::string& s, uint8_t fallback) {
    if (s == "0") return 0;
    if (s == "1" || s == "90") return 1;
    if (s == "2" || s == "180") return 2;
    if (s == "3" || s == "270") return 3;
    return fallback & 3;
}

DisplayState::DisplayState(size_t displayChars, size_t maxDepartures)
    : displayChars_(displayChars), maxDepartures_(maxDepartures) {}

DisplaySlot DisplayState::formatDeparture(const Departure& departure, size_t displayChars) {
    // The departing-now marker occupies two columns (" *" resting, "* " in
    // the alternate animation frame) so the '*' can wiggle in place.
    std::string countdownStr =
        departure.countdown <= 0 ? " *" : std::to_string(departure.countdown);
    return makeSlot(departure.line, departure.direction, countdownStr,
                    departure.countdown <= 0, displayChars);
}

DisplayFrame DisplayState::update(
    const std::vector<Departure>& departures,
    DisplayMode mode) {
    DisplayFrame frame;

    if (mode != mode_) {
        mode_ = mode;
        page_ = 0;
        departureIndex_ = -1;
    }

    // Deduplicate and sort by "line|trip"
    std::vector<std::string> lineKeys = sortedLineKeys(departures);

    if (lineKeys.empty()) {
        page_ = 0;
        departureIndex_ = -1;
        frame.noDepartures = true;
        return frame;
    }

    if (mode_ == DisplayMode::OneLine) {
        // One line per page: advance the page on every update and show the
        // next two departures of that line side by side.
        if (departureIndex_ < 0) {
            departureIndex_ = 0;
            page_ = 0;
        } else {
            page_++;
            if (page_ >= lineKeys.size()) {
                page_ = 0;
            }
        }

        auto matching = matchingDepartures(departures, lineKeys[page_]);
        if (!matching.empty()) {
            frame.slots[0] = formatDeparture(*matching[0], displayChars_);
        }
        if (matching.size() > 1) {
            frame.slots[1] = formatDeparture(*matching[1], displayChars_);
        }
        if (!frame.slots[0].visible && !frame.slots[1].visible) {
            frame.noDepartures = true;
        }
        return frame;
    }

    if (mode_ == DisplayMode::TwoLinesAllDepartures) {
        // Two lines per page, each showing both upcoming departures as
        // "X und Y"; every update advances to the next page of line groups.
        if (departureIndex_ < 0) {
            departureIndex_ = 0;
            page_ = 0;
        } else {
            page_++;
            size_t numPages = (lineKeys.size() + 1) / 2;
            if (page_ >= numPages) {
                page_ = 0;
            }
        }

        // the number of lines can shrink between updates
        if (lineKeys.size() <= page_ * 2) {
            page_ = 0;
        }

        auto fillSlot = [&](size_t slotIdx, const std::string& key) {
            auto matching = matchingDepartures(departures, key);
            if (matching.empty()) {
                return;
            }
            int next =
                matching.size() > 1 ? matching[1]->countdown : -1;
            frame.slots[slotIdx] =
                makeSlot(matching[0]->line, matching[0]->direction,
                         countdownPairText(matching[0]->countdown, next),
                         matching[0]->countdown <= 0, displayChars_);
        };

        fillSlot(0, lineKeys[page_ * 2]);
        if (lineKeys.size() > page_ * 2 + 1) {
            fillSlot(1, lineKeys[page_ * 2 + 1]);
        }
        return frame;
    }

    departureIndex_++;
    if (static_cast<size_t>(departureIndex_) >= maxDepartures_) {
        departureIndex_ = 0;
        page_++;
        size_t numPages = (lineKeys.size() + 1) / 2;
        if (numPages == 0 || page_ >= numPages) {
            page_ = 0;
        }
    }

    // the number of lines can shrink between updates
    if (lineKeys.size() <= page_ * 2) {
        page_ = 0;
    }

    auto fillSlot = [&](size_t slotIdx, const std::string& key) {
        auto matching = matchingDepartures(departures, key);
        if (matching.empty()) {
            return;
        }
        const Departure* chosen =
            matching[static_cast<size_t>(departureIndex_) % matching.size()];
        frame.slots[slotIdx] = formatDeparture(*chosen, displayChars_);
    };

    fillSlot(0, lineKeys[page_ * 2]);
    if (lineKeys.size() > page_ * 2 + 1) {
        fillSlot(1, lineKeys[page_ * 2 + 1]);
    }

    return frame;
}

size_t departureRows(const std::vector<Departure>& departures, size_t page,
                     DepartureRow* rows, size_t rowsPerPage) {
    for (size_t r = 0; r < rowsPerPage; r++) {
        rows[r] = DepartureRow{};
    }

    std::vector<std::string> lineKeys = sortedLineKeys(departures);
    if (lineKeys.empty() || rowsPerPage == 0) {
        return 0;
    }
    size_t numPages = (lineKeys.size() + rowsPerPage - 1) / rowsPerPage;
    size_t p = page % numPages;

    for (size_t r = 0; r < rowsPerPage; r++) {
        size_t keyIndex = p * rowsPerPage + r;
        if (keyIndex >= lineKeys.size()) {
            break;
        }
        auto matching = matchingDepartures(departures, lineKeys[keyIndex]);
        if (matching.empty()) {
            continue;
        }
        rows[r].line = matching[0]->line;
        rows[r].destination = matching[0]->direction;
        rows[r].countdown = matching[0]->countdown;
        if (matching.size() > 1) {
            rows[r].countdownNext = matching[1]->countdown;
        }
        rows[r].valid = true;
    }
    return numPages;
}

std::string formatDepartureRowMinutes(int countdown, int countdownNext) {
    std::string first = countdown <= 0 ? "jetzt" : std::to_string(countdown);
    if (countdownNext < 0 || (countdown <= 0 && countdownNext <= 0)) {
        return first;
    }
    std::string second =
        countdownNext <= 0 ? "jetzt" : std::to_string(countdownNext);
    return first + " und " + second;
}

int cachedCountdownMinutes(int64_t remainingUs) {
    constexpr int64_t MINUTE_US = 60LL * 1000000LL;
    if (remainingUs <= -MINUTE_US) {
        return -1;
    }
    if (remainingUs <= 0) {
        return 0;
    }
    return static_cast<int>((remainingUs + MINUTE_US - 1) / MINUTE_US);
}

}  // namespace oeffi
