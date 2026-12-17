#pragma once

#include <cstddef>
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

// Stateless paging for row displays (the e-ink keeps its page/index in RTC
// memory across deep sleep, so it cannot use the stateful DisplayState):
// fills `rows` with the line|trip groups of `page`, each row showing the
// departureIndex-th upcoming departure of its group (wrapping modulo the
// group's departure count). Returns the number of pages; 0 means there are
// no departures at all.
size_t departureRows(const std::vector<Departure>& departures, size_t page,
                     int departureIndex, DepartureRow* rows, size_t rowsPerPage);

}  // namespace oeffi
