#include "networking.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "config.h"

namespace networking {

void startHotspot() {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_AP);
    IPAddress ip(192, 168, 0, 1);
    IPAddress gateway(192, 168, 0, 1);
    IPAddress subnet(255, 255, 255, 0);
    WiFi.softAPConfig(ip, gateway, subnet);
    WiFi.softAP(AP_SSID, nullptr, 1, 0, 10);
    Serial.printf("[wifi] Hotspot '%s' started at %s\n", AP_SSID, AP_IP_STR);
}

void stopHotspot() {
    WiFi.softAPdisconnect(true);
}

void startWifiStation(const String& ssid, const String& password) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.persistent(false);
    WiFi.begin(ssid.c_str(), password.c_str());
    Serial.printf("[wifi] Connecting to '%s'...\n", ssid.c_str());
}

bool isWifiConnected() {
    return WiFi.status() == WL_CONNECTED;
}

void startMdns() {
    if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("http", "tcp", WEBSERVER_PORT);
        Serial.printf("[wifi] mDNS started: http://%s.local\n", MDNS_HOSTNAME);
    }
}

}  // namespace networking
