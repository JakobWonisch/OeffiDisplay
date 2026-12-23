#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "oeffi_types.h"

namespace oeffi {

class DisplayState {
  public:
    explicit DisplayState(size_t displayChars = 16, size_t maxDepartures = 2);

    DisplayFrame update(
        const std::vector<Departure>& departures,
        DisplayMode mode = DisplayMode::TwoLines);

    static DisplaySlot formatDeparture(const Departure& departure, size_t displayChars = 16);

  private:
    size_t displayChars_;
    size_t maxDepartures_;
    DisplayMode mode_ = DisplayMode::TwoLines;
    size_t page_ = 0;
    int departureIndex_ = -1;
};

// Stateless paging for row displays (the e-ink keeps its page in RTC memory
// across deep sleep, so it cannot use the stateful DisplayState): fills
// `rows` with the line|trip groups of `page`, each row showing the next two
// departures of its group (countdown + countdownNext). Returns the number
// of pages; 0 means there are no departures at all.
size_t departureRows(const std::vector<Departure>& departures, size_t page,
                     DepartureRow* rows, size_t rowsPerPage);

// Formats a DepartureRow's minutes field for the e-ink display, e.g.
// "4 und 15", "jetzt und 4", "jetzt", or "4".
std::string formatDepartureRowMinutes(int countdown, int countdownNext);

// Converts an RTC-cached remaining time (µs) back to whole countdown minutes.
// Keeps 0-minute ("jetzt") departures active for one minute (remainingUs in
// (-60s, 0]), and returns -1 once departed (remainingUs <= -60s).
int cachedCountdownMinutes(int64_t remainingUs);

}  // namespace oeffi
