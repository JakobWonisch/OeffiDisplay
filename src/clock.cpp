#include "clock.h"

#include <Arduino.h>
#include <time.h>

#include "config.h"

namespace oeffi_clock {
namespace {

constexpr time_t MIN_VALID_EPOCH = 1700000000;  // 2023-11: "clock is synced"

}  // namespace

int minutesOfDay() {
    if (time(nullptr) < MIN_VALID_EPOCH) {
        return -1;
    }
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    return t.tm_hour * 60 + t.tm_min;
}

int localDayKey() {
    if (time(nullptr) < MIN_VALID_EPOCH) {
        return -1;
    }
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    return t.tm_year * 1000 + t.tm_yday;
}

bool localTimeNow(int& hour, int& minute, int& second) {
    if (time(nullptr) < MIN_VALID_EPOCH) {
        return false;
    }
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    hour = t.tm_hour;
    minute = t.tm_min;
    second = t.tm_sec;
    return true;
}

bool localDateTimeNow(int& year, int& month, int& day, int& hour, int& minute,
                      int& second) {
    if (time(nullptr) < MIN_VALID_EPOCH) {
        return false;
    }
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    year = t.tm_year + 1900;
    month = t.tm_mon + 1;
    day = t.tm_mday;
    hour = t.tm_hour;
    minute = t.tm_min;
    second = t.tm_sec;
    return true;
}

void syncTime(uint32_t timeoutMs) {
    configTzTime(TZ_STRING, "pool.ntp.org", "time.cloudflare.com");
    uint32_t start = millis();
    while (time(nullptr) < MIN_VALID_EPOCH && millis() - start < timeoutMs) {
        delay(100);
    }
}

}  // namespace oeffi_clock
