#include "display_state.h"

#include <algorithm>
#include <set>

namespace oeffi {

DisplayState::DisplayState(size_t displayChars, size_t maxDepartures)
    : displayChars_(displayChars), maxDepartures_(maxDepartures) {}

DisplaySlot DisplayState::formatDeparture(const Departure& departure, size_t displayChars) {
    DisplaySlot slot;
    slot.visible = true;

    std::string countdownStr =
        departure.countdown > 0 ? std::to_string(departure.countdown) : "*";

    size_t cdLen = countdownStr.size();
    std::string lineTrunc =
        cdLen < displayChars ? utf8Truncate(departure.line, displayChars - cdLen) : "";
    size_t lineLen = utf8Length(lineTrunc);
    size_t pad = (lineLen + cdLen < displayChars) ? (displayChars - lineLen - cdLen) : 0;

    slot.topLine = lineTrunc + std::string(pad, ' ') + countdownStr;
    slot.bottomLine = utf8Truncate(departure.direction, displayChars);
    return slot;
}

DisplayFrame DisplayState::update(const std::vector<Departure>& departures) {
    DisplayFrame frame;

    // Deduplicate and sort by "line|trip"
    std::set<std::string> lineKeySet;
    for (const auto& d : departures) {
        lineKeySet.insert(d.line + "|" + d.trip);
    }
    std::vector<std::string> lineKeys(lineKeySet.begin(), lineKeySet.end());

    departureIndex_++;
    if (static_cast<size_t>(departureIndex_) >= maxDepartures_) {
        departureIndex_ = 0;
        page_++;
        size_t numPages = (lineKeys.size() + 1) / 2;
        if (numPages == 0 || page_ >= numPages) {
            page_ = 0;
        }
    }

    if (lineKeys.size() <= page_ * 2) {
        page_ = 0;
    }

    if (lineKeys.empty()) {
        frame.noDepartures = true;
        return frame;
    }

    auto fillSlot = [&](size_t slotIdx, const std::string& key) {
        auto sep = key.find('|');
        std::string line = key.substr(0, sep);
        std::string trip = (sep != std::string::npos) ? key.substr(sep + 1) : "";

        std::vector<const Departure*> matching;
        for (const auto& d : departures) {
            if (d.line == line && d.trip == trip) {
                matching.push_back(&d);
            }
        }
        if (matching.empty()) {
            return;
        }
        std::sort(matching.begin(), matching.end(),
                  [](const Departure* a, const Departure* b) {
                      return a->countdown < b->countdown;
                  });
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
