#pragma once

#include <cstdint>

// Wall-clock helpers shared by both variants. The POSIX clock is fed by
// SNTP (configTzTime with the Europe/Vienna rule from config.h); until the
// first sync completes, minutesOfDay() returns -1 and callers should treat
// quiet time as inactive.
namespace oeffi_clock {

// Minutes since local midnight, or -1 while the clock is not synced.
int minutesOfDay();

// Local calendar day key (tm_year * 1000 + tm_yday), or -1 while unsynced.
int localDayKey();

// Local wall time; false while the clock is not synced.
bool localTimeNow(int& hour, int& minute, int& second);

// Local wall date and time; false while the clock is not synced.
bool localDateTimeNow(int& year, int& month, int& day, int& hour, int& minute,
                      int& second);

// Starts (or refreshes) the SNTP sync and waits up to timeoutMs for a valid
// clock. timeoutMs == 0 returns immediately (sync continues in the
// background — fine for an always-on device).
void syncTime(uint32_t timeoutMs);

}  // namespace oeffi_clock
