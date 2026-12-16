#include "realtime_client.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include "config.h"
#include "wiener_linien_parser.h"

namespace realtime_client {

namespace {

void fail(std::string* outError, const std::string& reason) {
    if (outError) {
        *outError = reason;
    }
}

}  // namespace

bool fetchDepartures(
    const std::vector<oeffi::StopConfig>& stops,
    std::vector<oeffi::Departure>& outDepartures,
    std::string* outError) {
    outDepartures.clear();
    if (outError) {
        outError->clear();
    }
    if (stops.empty()) {
        return true;
    }

    std::string url = oeffi::buildWienerLinienUrl(stops);

    WiFiClientSecure client;
    // Skip CA pinning by default so CA rotations or missing NTP sync never break polling.
    client.setInsecure();

    HTTPClient http;
    // HTTP/1.0 avoids Transfer-Encoding: chunked so ArduinoJson can stream directly from WiFiClient.
    http.useHTTP10(true);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setReuse(false);

    if (!http.begin(client, url.c_str())) {
        Serial.println("[realtime] http.begin failed");
        fail(outError, "no connection");
        return false;
    }

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[realtime] HTTP error %d\n", code);
        http.end();
        fail(outError, "HTTP " + std::to_string(code));
        return false;
    }

    JsonDocument filter = oeffi::makeWienerLinienFilter();
    JsonDocument doc;
    DeserializationError err =
        deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter),
                        DeserializationOption::NestingLimit(oeffi::WIENER_LINIEN_JSON_NESTING_LIMIT));
    http.end();

    if (err != DeserializationError::Ok) {
        Serial.printf("[realtime] JSON parse error: %s\n", err.c_str());
        fail(outError, "bad response");
        return false;
    }

    outDepartures = oeffi::extractDepartures(doc, stops, REALTIME_NUMBER_DEPARTURES);
    return true;
}

}  // namespace realtime_client
