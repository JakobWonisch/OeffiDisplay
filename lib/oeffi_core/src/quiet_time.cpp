#include "oeffi_types.h"

namespace oeffi {

bool isQuietTime(int minutesOfDay, int startMin, int endMin) {
    if (minutesOfDay < 0 || startMin == endMin) {
        return false;
    }
    if (startMin < endMin) {
        return minutesOfDay >= startMin && minutesOfDay < endMin;
    }
    return minutesOfDay >= startMin || minutesOfDay < endMin;
}

int selectRefreshIntervalSec(const std::vector<Departure>& departures,
                             int coarseIntervalSec,
                             int fineIntervalSec,
                             int thresholdMin) {
    for (const auto& d : departures) {
        if (d.countdown <= thresholdMin) {
            return fineIntervalSec;
        }
    }
    return coarseIntervalSec;
}

}  // namespace oeffi
