#include "display_state.h"

#include <algorithm>
#include <set>

namespace oeffi {

DisplayMode displayModeFromString(const std::string& s) {
    if (s == "one_line") {
        return DisplayMode::OneLine;
    }
    return DisplayMode::TwoLines;
}

std::string displayModeToString(DisplayMode mode) {
    switch (mode) {
        case DisplayMode::OneLine:
            return "one_line";
        case DisplayMode::TwoLines:
        default:
            return "two_lines";
    }
}

DisplayState::DisplayState(size_t displayChars, size_t maxDepartures)
    : displayChars_(displayChars), maxDepartures_(maxDepartures) {}

DisplaySlot DisplayState::formatDeparture(const Departure& departure, size_t displayChars) {
    DisplaySlot slot;
    slot.visible = true;
    slot.departingNow = departure.countdown <= 0;

    // The departing-now marker occupies two columns (" *" resting, "* " in
    // the alternate animation frame) so the '*' can wiggle in place.
    std::string countdownStr =
        slot.departingNow ? " *" : std::to_string(departure.countdown);

    size_t cdLen = countdownStr.size();
    std::string lineTrunc =
        cdLen < displayChars ? utf8Truncate(departure.line, displayChars - cdLen) : "";
    size_t lineLen = utf8Length(lineTrunc);
    size_t pad = (lineLen + cdLen < displayChars) ? (displayChars - lineLen - cdLen) : 0;

    slot.topLine = lineTrunc + std::string(pad, ' ') + countdownStr;
    slot.bottomLine = utf8Truncate(departure.direction, displayChars);
    return slot;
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
    std::set<std::string> lineKeySet;
    for (const auto& d : departures) {
        lineKeySet.insert(d.line + "|" + d.trip);
    }
    std::vector<std::string> lineKeys(lineKeySet.begin(), lineKeySet.end());

    if (lineKeys.empty()) {
        page_ = 0;
        departureIndex_ = -1;
        frame.noDepartures = true;
        return frame;
    }

    // Collects the departures for a "line|trip" key sorted by countdown.
    auto matchingDepartures = [&](const std::string& key) {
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
    };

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

        auto matching = matchingDepartures(lineKeys[page_]);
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
        auto matching = matchingDepartures(key);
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

}  // namespace oeffi
