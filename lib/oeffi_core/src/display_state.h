#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "oeffi_types.h"

namespace oeffi {

class DisplayState {
  public:
    explicit DisplayState(size_t displayChars = 16, size_t maxDepartures = 2);

    DisplayFrame update(const std::vector<Departure>& departures);

    static DisplaySlot formatDeparture(const Departure& departure, size_t displayChars = 16);

  private:
    size_t displayChars_;
    size_t maxDepartures_;
    size_t page_ = 0;
    int departureIndex_ = -1;
};

}  // namespace oeffi
