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

}  // namespace oeffi
