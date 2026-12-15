#include "power.h"

#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <cstring>

#include "config.h"
#include "networking.h"

namespace battery_power {
namespace {

constexpr uint32_t RTC_MAGIC = 0x0EFF1001;
RTC_DATA_ATTR RtcState rtc;

void storeWifiParams() {
    uint8_t* bssid = WiFi.BSSID();
    if (bssid) {
        rtc.wifiChannel = WiFi.channel();
        memcpy(rtc.wifiBssid, bssid, sizeof(rtc.wifiBssid));
        rtc.wifiParamsValid = 1;
    }
}

}  // namespace

void begin() {
    if (rtc.magic != RTC_MAGIC) {
        memset(&rtc, 0, sizeof(rtc));
        rtc.magic = RTC_MAGIC;
    }
    rtc.bootCount++;
    pinMode(REED_SWITCH_PIN, INPUT_PULLUP);
}

bool isReedClosed() {
    return digitalRead(REED_SWITCH_PIN) == REED_CLOSED_LEVEL;
}

bool connectWifi(const String& ssid, const String& password) {
    networking::stopHotspot();
    WiFi.mode(WIFI_STA);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);

    if (rtc.wifiParamsValid) {
        Serial.printf("[wifi] Fast connect to '%s' (ch %u)\n", ssid.c_str(), rtc.wifiChannel);
        WiFi.begin(ssid.c_str(), password.c_str(), rtc.wifiChannel, rtc.wifiBssid, true);
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_FAST_TIMEOUT_MS) {
            delay(50);
        }
    }

    if (WiFi.status() != WL_CONNECTED) {
        if (rtc.wifiParamsValid) {
            Serial.println("[wifi] Fast connect failed; falling back to full scan");
            rtc.wifiParamsValid = 0;
            WiFi.disconnect();
        }
        Serial.printf("[wifi] Connecting to '%s'...\n", ssid.c_str());
        WiFi.begin(ssid.c_str(), password.c_str());
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_CONNECT_TIMEOUT_MS) {
            delay(100);
        }
    }

    if (WiFi.status() == WL_CONNECTED) {
        storeWifiParams();
        Serial.printf("[wifi] Connected to '%s' (%s)\n", ssid.c_str(),
                      WiFi.localIP().toString().c_str());
        return true;
    }
    Serial.println("[wifi] Connect failed");
    return false;
}

void markFirmwareValidOnce() {
    if (strncmp(rtc.markedFwVersion, FIRMWARE_VERSION, sizeof(rtc.markedFwVersion)) == 0) {
        return;
    }
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        strncpy(rtc.markedFwVersion, FIRMWARE_VERSION, sizeof(rtc.markedFwVersion) - 1);
        rtc.markedFwVersion[sizeof(rtc.markedFwVersion) - 1] = '\0';
        Serial.println("[ota] Current firmware marked valid");
    }
}

bool isOtaCheckDue() {
    return rtc.bootCount % OTA_CHECK_EVERY_N_WAKES == 0;
}

bool isFullRefreshDue() {
    return rtc.bootCount % EINK_FULL_REFRESH_EVERY_N_WAKES == 0;
}

uint32_t bootCount() {
    return rtc.bootCount;
}

[[noreturn]] void sleepDeep(uint64_t intervalUs) {
    esp_sleep_enable_timer_wakeup(intervalUs);

    if (!isReedClosed()) {
        // A closed reed switch would fire the GPIO wakeup immediately after
        // entering sleep, so only arm it while the switch is open. The ESP32-C3
        // has no ext0/ext1; deep-sleep GPIO wakeup only works on RTC pins
        // (GPIO0-5). Internal pull-up is configured automatically based on the
        // wakeup level; an external pull-up is still recommended for LOW wake.
        esp_deep_sleep_enable_gpio_wakeup(1ULL << REED_SWITCH_PIN,
                                          ESP_GPIO_WAKEUP_GPIO_LOW);
    } else {
        Serial.println("[sleep] Reed switch still closed; reed wake skipped");
    }

    Serial.printf("[sleep] Deep sleep for %llus\n",
                  static_cast<unsigned long long>(intervalUs / 1000000ULL));
    Serial.flush();
    esp_deep_sleep_start();
}

[[noreturn]] void sleepUntilNextWake() {
    sleepDeep(WAKE_INTERVAL_US);
}

}  // namespace battery_power
