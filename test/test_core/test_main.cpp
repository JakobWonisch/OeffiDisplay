#include <unity.h>

#include "display_state.h"
#include "oeffi_types.h"
#include "remote_config.h"
#include "semver.h"
#include "wiener_linien_parser.h"

using namespace oeffi;

void test_parse_stops_query() {
    auto stops = parseStopsQuery("433+276-1-472-2,4411+301-1");
    TEST_ASSERT_EQUAL(2, stops.size());
    TEST_ASSERT_EQUAL_STRING("433", stops[0].stopId.c_str());
    TEST_ASSERT_EQUAL(2, stops[0].directions.size());
    TEST_ASSERT_EQUAL_STRING("276", stops[0].directions[0].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("1", stops[0].directions[0].directionId.c_str());
    TEST_ASSERT_EQUAL_STRING("472", stops[0].directions[1].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("2", stops[0].directions[1].directionId.c_str());

    TEST_ASSERT_EQUAL_STRING("4411", stops[1].stopId.c_str());
    TEST_ASSERT_EQUAL(1, stops[1].directions.size());
    TEST_ASSERT_EQUAL_STRING("301", stops[1].directions[0].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("1", stops[1].directions[0].directionId.c_str());

    // WebServer decodes '+' to ' ' in query parameters
    auto decoded = parseStopsQuery("433 276-1-472-2,4411 301-1");
    TEST_ASSERT_EQUAL(2, decoded.size());
    TEST_ASSERT_EQUAL_STRING("433", decoded[0].stopId.c_str());
    TEST_ASSERT_EQUAL(2, decoded[0].directions.size());
    TEST_ASSERT_EQUAL_STRING("4411", decoded[1].stopId.c_str());

    // Platform RBL suffix: lineId-directionId_rbl
    auto withRbl = parseStopsQuery("1534+118-2_1560-152-2_1560");
    TEST_ASSERT_EQUAL(1, withRbl.size());
    TEST_ASSERT_EQUAL_STRING("1534", withRbl[0].stopId.c_str());
    TEST_ASSERT_EQUAL(2, withRbl[0].directions.size());
    TEST_ASSERT_EQUAL_STRING("118", withRbl[0].directions[0].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("2", withRbl[0].directions[0].directionId.c_str());
    TEST_ASSERT_EQUAL_STRING("1560", withRbl[0].directions[0].rbl.c_str());
    TEST_ASSERT_EQUAL_STRING("152", withRbl[0].directions[1].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("2", withRbl[0].directions[1].directionId.c_str());
    TEST_ASSERT_EQUAL_STRING("1560", withRbl[0].directions[1].rbl.c_str());

    // Reject non-numeric / script-injection payloads (including bad RBL)
    auto injected = parseStopsQuery("</script><script>alert(1)</script>+1-2,433+<img src=x>-1-118-2_abc");
    TEST_ASSERT_EQUAL(1, injected.size());
    TEST_ASSERT_EQUAL_STRING("433", injected[0].stopId.c_str());
    TEST_ASSERT_EQUAL(0, injected[0].directions.size());
}

void test_stops_json_roundtrip() {
    auto stops = parseStopsQuery("433+276-1,1534+118-2_1560");
    std::string json = stopsToJson(stops);
    auto restored = stopsFromJson(json);
    TEST_ASSERT_EQUAL(2, restored.size());
    TEST_ASSERT_EQUAL_STRING("433", restored[0].stopId.c_str());
    TEST_ASSERT_EQUAL_STRING("276", restored[0].directions[0].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("", restored[0].directions[0].rbl.c_str());
    TEST_ASSERT_EQUAL_STRING("1534", restored[1].stopId.c_str());
    TEST_ASSERT_EQUAL_STRING("118", restored[1].directions[0].lineId.c_str());
    TEST_ASSERT_EQUAL_STRING("1560", restored[1].directions[0].rbl.c_str());
}

void test_build_wiener_linien_url() {
    // Legacy config without RBL keeps stopId + aArea=1
    auto legacy = parseStopsQuery("4411+301-1,1534+201-2,4411+301-2");
    TEST_ASSERT_EQUAL_STRING(
        "https://www.wienerlinien.at/ogd_realtime/monitor?stopId=4411&stopId=1534&aArea=1",
        buildWienerLinienUrl(legacy).c_str());

    // Platform-specific RBL config queries only the exact platform(s) without aArea=1
    auto rblOnly = parseStopsQuery("1534+118-2_1560-152-2_1560");
    TEST_ASSERT_EQUAL_STRING(
        "https://www.wienerlinien.at/ogd_realtime/monitor?stopId=1560",
        buildWienerLinienUrl(rblOnly).c_str());
}

void test_wiener_linien_streaming_filter_parser() {
    const std::string sample = R"({
        "data": {
            "monitors": [
                {
                    "locationStop": {
                        "type": "Feature",
                        "geometry": {"type": "Point", "coordinates": [16.3, 48.1]},
                        "properties": {
                            "name": "60201211",
                            "title": "Schönbrunn U",
                            "attributes": {"rbl": 4411}
                        }
                    },
                    "lines": [
                        {
                            "name": "U4",
                            "towards": "Heiligenstadt",
                            "direction": "H",
                            "lineId": 304,
                            "richtungsId": "1",
                            "barrierFree": true,
                            "departures": {
                                "departure": [
                                    {"departureTime": {"countdown": 0, "timePlanned": "2026-12-15T01:00:00"}},
                                    {"departureTime": {"countdown": 5}},
                                    {"departureTime": {"countdown": 11}}
                                ]
                            }
                        }
                    ]
                },
                {
                    "locationStop": {
                        "properties": {
                            "name": "60201211",
                            "attributes": {"rbl": 4412}
                        }
                    },
                    "lines": [
                        {
                            "name": "U4",
                            "towards": "Hütteldorf",
                            "direction": "R",
                            "lineId": 304,
                            "richtungsId": "2",
                            "departures": {
                                "departure": [
                                    {"departureTime": {"countdown": 3}}
                                ]
                            }
                        },
                        {
                            "name": "10A",
                            "towards": "Niederhofstraße",
                            "direction": "H",
                            "lineId": 410,
                            "richtungsId": "1",
                            "departures": {
                                "departure": [
                                    {"departureTime": {"countdown": 7}}
                                ]
                            }
                        }
                    ]
                },
                {
                    "locationStop": {
                        "properties": {
                            "name": "60209999",
                            "attributes": {"rbl": 9999}
                        }
                    },
                    "lines": [
                        {
                            "name": "U4",
                            "towards": "Other Station",
                            "direction": "H",
                            "lineId": 304,
                            "richtungsId": "1",
                            "departures": {
                                "departure": [
                                    {"departureTime": {"countdown": 1}}
                                ]
                            }
                        }
                    ]
                }
            ]
        }
    })";

    // Request stop 4411 (DIVA 60201211), line 304 both directions 1 and 2
    // Should match rbl 4411 AND rbl 4412 (same DIVA), ignore 10A and DIVA 60209999,
    // and cap at 2 departures per line.
    auto stops = parseStopsQuery("4411+304-1-304-2");
    std::vector<Departure> deps;
    TEST_ASSERT_TRUE(parseWienerLinienJson(sample, stops, deps, 2));
    TEST_ASSERT_EQUAL(3, deps.size());
    TEST_ASSERT_EQUAL_STRING("U4", deps[0].line.c_str());
    TEST_ASSERT_EQUAL_STRING("Heiligenstadt", deps[0].direction.c_str());
    TEST_ASSERT_EQUAL(0, deps[0].countdown);
    TEST_ASSERT_EQUAL(5, deps[1].countdown);
    TEST_ASSERT_EQUAL_STRING("Hütteldorf", deps[2].direction.c_str());
    TEST_ASSERT_EQUAL(3, deps[2].countdown);
}

void test_wiener_linien_rbl_platform_filtering() {
    // At Rustengasse (DIVA 60201132), line 18 richtungsId=2 runs on BOTH
    // rbl=1560 (eastbound towards Burggasse/Westbahnhof) and rbl=1534
    // (westbound depot pull-in towards Winckelmannstraße). Selecting rbl=1560
    // must exclude the opposite-platform rbl=1534 departure.
    const std::string sample = R"({
        "data": {
            "monitors": [
                {
                    "locationStop": {
                        "properties": {"name": "60201132", "attributes": {"rbl": 1534}}
                    },
                    "lines": [
                        {
                            "name": "18", "towards": "Winckelmannstraße", "direction": "R",
                            "lineId": 118, "richtungsId": "2",
                            "departures": {"departure": [{"departureTime": {"countdown": 4}}]}
                        },
                        {
                            "name": "9", "towards": "Winckelmannstraße", "direction": "H",
                            "lineId": 109, "richtungsId": "1",
                            "departures": {"departure": [{"departureTime": {"countdown": 6}}]}
                        }
                    ]
                },
                {
                    "locationStop": {
                        "properties": {"name": "60201132", "attributes": {"rbl": 1560}}
                    },
                    "lines": [
                        {
                            "name": "18", "towards": "Burggasse, Stadthalle U", "direction": "R",
                            "lineId": 118, "richtungsId": "2",
                            "departures": {"departure": [{"departureTime": {"countdown": 7}}]}
                        },
                        {
                            "name": "60", "towards": "Westbahnhof S U", "direction": "R",
                            "lineId": 160, "richtungsId": "2",
                            "departures": {"departure": [{"departureTime": {"countdown": 2}}]}
                        }
                    ]
                }
            ]
        }
    })";

    auto stops = parseStopsQuery("1534+118-2_1560-160-2_1560");
    std::vector<Departure> deps;
    TEST_ASSERT_TRUE(parseWienerLinienJson(sample, stops, deps, 2));
    TEST_ASSERT_EQUAL(2, deps.size());
    TEST_ASSERT_EQUAL_STRING("18", deps[0].line.c_str());
    TEST_ASSERT_EQUAL_STRING("Burggasse, Stadthalle U", deps[0].direction.c_str());
    TEST_ASSERT_EQUAL(7, deps[0].countdown);
    TEST_ASSERT_EQUAL_STRING("60", deps[1].line.c_str());
    TEST_ASSERT_EQUAL_STRING("Westbahnhof S U", deps[1].direction.c_str());
    TEST_ASSERT_EQUAL(2, deps[1].countdown);
}

void test_wiener_linien_deep_nesting() {
    // Real responses can nest past ArduinoJson's default limit of 10
    // (departureTime alone sits at level 10); filtered-out fields still count.
    const std::string sample = R"({
        "data": {"monitors": [{
            "locationStop": {"properties": {"name": "60201211", "attributes": {"rbl": 4411}}},
            "lines": [{
                "name": "U4", "towards": "Heiligenstadt", "direction": "H",
                "lineId": 304, "richtungsId": "1",
                "departures": {"departure": [{
                    "departureTime": {"countdown": 4},
                    "vehicle": {"detail": {"deep": {"deeper": [{"deepest": 1}]}}}
                }]}
            }]
        }]
    }})";

    auto stops = parseStopsQuery("4411+304-1");
    std::vector<Departure> deps;
    TEST_ASSERT_TRUE(parseWienerLinienJson(sample, stops, deps, 2));
    TEST_ASSERT_EQUAL(1, deps.size());
    TEST_ASSERT_EQUAL(4, deps[0].countdown);
}

void test_display_state_formatting_and_utf8() {
    Departure d1{"U4", "Hütteldorf Bahnhof West", "R", 0};
    auto slot1 = DisplayState::formatDeparture(d1, 16);
    TEST_ASSERT_EQUAL_STRING("U4             *", slot1.topLine.c_str());
    TEST_ASSERT_TRUE(slot1.departingNow);
    TEST_ASSERT_EQUAL(16, utf8Length(slot1.bottomLine));
    TEST_ASSERT_EQUAL_STRING("Hütteldorf Bahnh", slot1.bottomLine.c_str());

    Departure d2{"72A", "Gasometer U", "H", 12};
    auto slot2 = DisplayState::formatDeparture(d2, 16);
    TEST_ASSERT_EQUAL_STRING("72A           12", slot2.topLine.c_str());
    TEST_ASSERT_FALSE(slot2.departingNow);
    TEST_ASSERT_EQUAL_STRING("Gasometer U", slot2.bottomLine.c_str());
}

void test_display_state_pagination() {
    DisplayState state(16, 2);
    std::vector<Departure> deps = {
        {"10A", "Dest A", "H", 2},
        {"10A", "Dest A", "H", 9},
        {"U4", "Heiligenstadt", "H", 1},
        {"U6", "Floridsdorf", "H", 4},
    };

    // Cycle 0: page 0, dep index 0 -> 10A(2), U4(1)
    auto f0 = state.update(deps);
    TEST_ASSERT_FALSE(f0.noDepartures);
    TEST_ASSERT_TRUE(f0.slots[0].visible);
    TEST_ASSERT_TRUE(f0.slots[1].visible);
    TEST_ASSERT_EQUAL_STRING("10A            2", f0.slots[0].topLine.c_str());
    TEST_ASSERT_EQUAL_STRING("U4             1", f0.slots[1].topLine.c_str());

    // Cycle 1: page 0, dep index 1 -> 10A(9), U4(1) (wraps modulo 1)
    auto f1 = state.update(deps);
    TEST_ASSERT_EQUAL_STRING("10A            9", f1.slots[0].topLine.c_str());
    TEST_ASSERT_EQUAL_STRING("U4             1", f1.slots[1].topLine.c_str());

    // Cycle 2: page 1, dep index 0 -> U6(4), slot 1 empty
    auto f2 = state.update(deps);
    TEST_ASSERT_TRUE(f2.slots[0].visible);
    TEST_ASSERT_FALSE(f2.slots[1].visible);
    TEST_ASSERT_EQUAL_STRING("U6             4", f2.slots[0].topLine.c_str());
}

void test_display_mode_strings() {
    TEST_ASSERT_TRUE(displayModeFromString("two_lines") == DisplayMode::TwoLines);
    TEST_ASSERT_TRUE(displayModeFromString("one_line") == DisplayMode::OneLine);
    TEST_ASSERT_TRUE(displayModeFromString("two_lines_all") == DisplayMode::TwoLinesAllDepartures);
    TEST_ASSERT_TRUE(displayModeFromString("") == DisplayMode::TwoLines);
    TEST_ASSERT_TRUE(displayModeFromString("garbage") == DisplayMode::TwoLines);
    TEST_ASSERT_EQUAL_STRING("two_lines", displayModeToString(DisplayMode::TwoLines).c_str());
    TEST_ASSERT_EQUAL_STRING("one_line", displayModeToString(DisplayMode::OneLine).c_str());
    TEST_ASSERT_EQUAL_STRING("two_lines_all", displayModeToString(DisplayMode::TwoLinesAllDepartures).c_str());
}

void test_parse_display_rotation() {
    TEST_ASSERT_EQUAL_UINT8(0, parseDisplayRotation("0", 2));
    TEST_ASSERT_EQUAL_UINT8(1, parseDisplayRotation("1", 0));
    TEST_ASSERT_EQUAL_UINT8(2, parseDisplayRotation("2", 0));
    TEST_ASSERT_EQUAL_UINT8(3, parseDisplayRotation("3", 0));
    TEST_ASSERT_EQUAL_UINT8(1, parseDisplayRotation("90", 0));
    TEST_ASSERT_EQUAL_UINT8(2, parseDisplayRotation("180", 0));
    TEST_ASSERT_EQUAL_UINT8(3, parseDisplayRotation("270", 0));
    TEST_ASSERT_EQUAL_UINT8(1, parseDisplayRotation("", 1));
    TEST_ASSERT_EQUAL_UINT8(2, parseDisplayRotation("4", 2));
    TEST_ASSERT_EQUAL_UINT8(3, parseDisplayRotation("garbage", 3));
    TEST_ASSERT_EQUAL_UINT8(1, parseDisplayRotation("bad", 5));
}

void test_display_state_one_line_mode() {
    DisplayState state(16, 2);
    std::vector<Departure> deps = {
        {"10A", "Dest A", "H", 2},
        {"10A", "Dest A", "H", 9},
        {"U4", "Heiligenstadt", "H", 1},
        {"U4", "Heiligenstadt", "H", 7},
        {"U6", "Floridsdorf", "H", 4},
    };

    // First update: page 0 -> both departures of 10A fill the two slots.
    auto f0 = state.update(deps, DisplayMode::OneLine);
    TEST_ASSERT_FALSE(f0.noDepartures);
    TEST_ASSERT_TRUE(f0.slots[0].visible);
    TEST_ASSERT_TRUE(f0.slots[1].visible);
    TEST_ASSERT_EQUAL_STRING("10A            2", f0.slots[0].topLine.c_str());
    TEST_ASSERT_EQUAL_STRING("10A            9", f0.slots[1].topLine.c_str());

    // Second update: page advances to the next line (U4).
    auto f1 = state.update(deps, DisplayMode::OneLine);
    TEST_ASSERT_EQUAL_STRING("U4             1", f1.slots[0].topLine.c_str());
    TEST_ASSERT_EQUAL_STRING("U4             7", f1.slots[1].topLine.c_str());

    // Third update: U6 has only one departure, second slot stays empty.
    auto f2 = state.update(deps, DisplayMode::OneLine);
    TEST_ASSERT_EQUAL_STRING("U6             4", f2.slots[0].topLine.c_str());
    TEST_ASSERT_FALSE(f2.slots[1].visible);

    // Fourth update: wraps back to the first line.
    auto f3 = state.update(deps, DisplayMode::OneLine);
    TEST_ASSERT_EQUAL_STRING("10A            2", f3.slots[0].topLine.c_str());

    // Switching back to two-lines mode resets paging: first update shows
    // page 0 with two different lines.
    auto f4 = state.update(deps, DisplayMode::TwoLines);
    TEST_ASSERT_EQUAL_STRING("10A            2", f4.slots[0].topLine.c_str());
    TEST_ASSERT_EQUAL_STRING("U4             1", f4.slots[1].topLine.c_str());
}

void test_display_state_all_departures_mode() {
    DisplayState state(16, 2);
    std::vector<Departure> deps = {
        {"10A", "Dest A", "H", 2},
        {"10A", "Dest A", "H", 9},
        {"U4", "Heiligenstadt", "H", 1},
        {"U6", "Floridsdorf", "H", 4},
    };

    // Page 0: 10A shows both departures as "2 und 9"; U4 has only one.
    auto f0 = state.update(deps, DisplayMode::TwoLinesAllDepartures);
    TEST_ASSERT_FALSE(f0.noDepartures);
    TEST_ASSERT_TRUE(f0.slots[0].visible);
    TEST_ASSERT_TRUE(f0.slots[1].visible);
    TEST_ASSERT_EQUAL_STRING("10A      2 und 9", f0.slots[0].topLine.c_str());
    TEST_ASSERT_EQUAL_STRING("Dest A", f0.slots[0].bottomLine.c_str());
    TEST_ASSERT_EQUAL_STRING("U4             1", f0.slots[1].topLine.c_str());

    // Page 1: U6 alone, second slot stays empty.
    auto f1 = state.update(deps, DisplayMode::TwoLinesAllDepartures);
    TEST_ASSERT_TRUE(f1.slots[0].visible);
    TEST_ASSERT_FALSE(f1.slots[1].visible);
    TEST_ASSERT_EQUAL_STRING("U6             4", f1.slots[0].topLine.c_str());

    // Wraps back to page 0.
    auto f2 = state.update(deps, DisplayMode::TwoLinesAllDepartures);
    TEST_ASSERT_EQUAL_STRING("10A      2 und 9", f2.slots[0].topLine.c_str());
}

void test_display_state_all_departures_departing_now() {
    // A departing-now first countdown renders as " * und x"; the marker
    // keeps a spare column in front so the wall '*' wiggle has room.
    DisplayState state(16, 2);
    std::vector<Departure> deps = {
        {"U4", "Heiligenstadt", "H", 0},
        {"U4", "Heiligenstadt", "H", 7},
    };

    auto f = state.update(deps, DisplayMode::TwoLinesAllDepartures);
    TEST_ASSERT_TRUE(f.slots[0].departingNow);
    TEST_ASSERT_EQUAL_STRING("U4       * und 7", f.slots[0].topLine.c_str());
}

void test_departure_rows() {
    // Sorted line|trip order: 10A, 52, D, U4, U6 -> two pages of 3 rows.
    std::vector<Departure> deps = {
        {"10A", "Dest A", "H", 2},
        {"10A", "Dest A", "H", 9},
        {"52", "Westbahnhof", "H", 6},
        {"D", "Ring", "H", 8},
        {"U4", "Heiligenstadt", "H", 1},
        {"U4", "Heiligenstadt", "H", 4},
        {"U6", "Floridsdorf", "H", 4},
    };
    DepartureRow rows[3];

    // Page 0: next + next-next departures of 10A, 52, D.
    TEST_ASSERT_EQUAL(2, departureRows(deps, 0, rows, 3));
    TEST_ASSERT_TRUE(rows[0].valid);
    TEST_ASSERT_EQUAL_STRING("10A", rows[0].line.c_str());
    TEST_ASSERT_EQUAL_STRING("Dest A", rows[0].destination.c_str());
    TEST_ASSERT_EQUAL(2, rows[0].countdown);
    TEST_ASSERT_EQUAL(9, rows[0].countdownNext);  // "the one after next"
    TEST_ASSERT_EQUAL_STRING("52", rows[1].line.c_str());
    TEST_ASSERT_EQUAL(6, rows[1].countdown);
    TEST_ASSERT_EQUAL(-1, rows[1].countdownNext);  // single departure: no "dann"
    TEST_ASSERT_EQUAL_STRING("D", rows[2].line.c_str());
    TEST_ASSERT_EQUAL(-1, rows[2].countdownNext);

    // Page 1: U4 + U6; last row stays invalid (and is cleared).
    departureRows(deps, 1, rows, 3);
    TEST_ASSERT_EQUAL_STRING("U4", rows[0].line.c_str());
    TEST_ASSERT_EQUAL(1, rows[0].countdown);
    TEST_ASSERT_EQUAL(4, rows[0].countdownNext);
    TEST_ASSERT_EQUAL_STRING("U6", rows[1].line.c_str());
    TEST_ASSERT_EQUAL(-1, rows[1].countdownNext);
    TEST_ASSERT_FALSE(rows[2].valid);

    // Page index wraps modulo the page count.
    departureRows(deps, 2, rows, 3);
    TEST_ASSERT_EQUAL_STRING("10A", rows[0].line.c_str());

    // No departures -> 0 pages, all rows invalid.
    TEST_ASSERT_EQUAL(0, departureRows({}, 0, rows, 3));
    TEST_ASSERT_FALSE(rows[0].valid);
}

void test_format_departure_row_minutes() {
    TEST_ASSERT_EQUAL_STRING("jetzt", formatDepartureRowMinutes(0, -1).c_str());
    TEST_ASSERT_EQUAL_STRING("jetzt und 4", formatDepartureRowMinutes(0, 4).c_str());
    TEST_ASSERT_EQUAL_STRING("jetzt und 15", formatDepartureRowMinutes(0, 15).c_str());
    TEST_ASSERT_EQUAL_STRING("jetzt", formatDepartureRowMinutes(0, 0).c_str());
    TEST_ASSERT_EQUAL_STRING("4", formatDepartureRowMinutes(4, -1).c_str());
    TEST_ASSERT_EQUAL_STRING("4 und 15", formatDepartureRowMinutes(4, 15).c_str());
}

void test_cached_countdown_minutes() {
    constexpr int64_t MIN = 60LL * 1000000LL;
    constexpr int64_t SEC = 1000000LL;

    // Fresh countdown == 0 stays active ("jetzt") for a full minute, then drops.
    TEST_ASSERT_EQUAL(0, cachedCountdownMinutes(0));
    TEST_ASSERT_EQUAL(0, cachedCountdownMinutes(-15 * SEC));
    TEST_ASSERT_EQUAL(0, cachedCountdownMinutes(-45 * SEC));
    TEST_ASSERT_EQUAL(0, cachedCountdownMinutes(-MIN + 1));
    TEST_ASSERT_EQUAL(-1, cachedCountdownMinutes(-MIN));
    TEST_ASSERT_EQUAL(-1, cachedCountdownMinutes(-75 * SEC));

    // Positive countdowns tick down to 0 ("jetzt") before expiring.
    TEST_ASSERT_EQUAL(4, cachedCountdownMinutes(4 * MIN));
    TEST_ASSERT_EQUAL(4, cachedCountdownMinutes(4 * MIN - 15 * SEC));
    TEST_ASSERT_EQUAL(3, cachedCountdownMinutes(3 * MIN));
    TEST_ASSERT_EQUAL(1, cachedCountdownMinutes(1 * MIN));
    TEST_ASSERT_EQUAL(1, cachedCountdownMinutes(15 * SEC));
    TEST_ASSERT_EQUAL(1, cachedCountdownMinutes(1));
}

void test_quiet_time() {
    // Default window 01:00-05:00 (60-300).
    TEST_ASSERT_TRUE(isQuietTime(60, 60, 300));
    TEST_ASSERT_TRUE(isQuietTime(180, 60, 300));
    TEST_ASSERT_TRUE(isQuietTime(299, 60, 300));
    TEST_ASSERT_FALSE(isQuietTime(300, 60, 300));  // end exclusive
    TEST_ASSERT_FALSE(isQuietTime(59, 60, 300));
    TEST_ASSERT_FALSE(isQuietTime(720, 60, 300));

    // Wrap-around window 23:00-06:00 spans midnight.
    TEST_ASSERT_TRUE(isQuietTime(1380, 1380, 360));
    TEST_ASSERT_TRUE(isQuietTime(0, 1380, 360));
    TEST_ASSERT_TRUE(isQuietTime(359, 1380, 360));
    TEST_ASSERT_FALSE(isQuietTime(360, 1380, 360));
    TEST_ASSERT_FALSE(isQuietTime(1200, 1380, 360));

    // start == end disables quiet time entirely; unsynced clock (-1) too.
    TEST_ASSERT_FALSE(isQuietTime(120, 120, 120));
    TEST_ASSERT_FALSE(isQuietTime(-1, 60, 300));
}

void test_select_refresh_interval() {
    // Empty departures -> coarse interval (60s)
    TEST_ASSERT_EQUAL(60, selectRefreshIntervalSec({}, 60, 30, 2));

    // All departures > 2 min -> coarse interval (60s)
    std::vector<Departure> far = {
        {"U4", "Heiligenstadt", "H", 3},
        {"18", "Burggasse", "R", 7},
    };
    TEST_ASSERT_EQUAL(60, selectRefreshIntervalSec(far, 60, 30, 2));

    // Any departure <= 2 min -> fine interval (30s or custom)
    std::vector<Departure> atTwo = {
        {"U4", "Heiligenstadt", "H", 5},
        {"18", "Burggasse", "R", 2},
    };
    TEST_ASSERT_EQUAL(30, selectRefreshIntervalSec(atTwo, 60, 30, 2));
    TEST_ASSERT_EQUAL(15, selectRefreshIntervalSec(atTwo, 60, 15, 2));

    // Departing now (countdown 0) -> fine interval
    std::vector<Departure> now = {
        {"U4", "Heiligenstadt", "H", 0},
    };
    TEST_ASSERT_EQUAL(30, selectRefreshIntervalSec(now, 60, 30, 2));
}

void test_daily_ota_due() {
    constexpr int THREE_AM = 3 * 60;
    // Unsynced clock never triggers
    TEST_ASSERT_FALSE(isDailyOtaDue(-1, THREE_AM, THREE_AM, -1));
    TEST_ASSERT_FALSE(isDailyOtaDue(126001, -1, THREE_AM, -1));
    // Before 03:00 does not trigger
    TEST_ASSERT_FALSE(isDailyOtaDue(126001, THREE_AM - 1, THREE_AM, -1));
    // At and after 03:00 triggers once for that day
    TEST_ASSERT_TRUE(isDailyOtaDue(126001, THREE_AM, THREE_AM, -1));
    TEST_ASSERT_TRUE(isDailyOtaDue(126001, THREE_AM + 15, THREE_AM, 126000));
    TEST_ASSERT_FALSE(isDailyOtaDue(126001, THREE_AM + 15, THREE_AM, 126001));
    // Next day before 03:00 waits; at 03:00 triggers again
    TEST_ASSERT_FALSE(isDailyOtaDue(126002, THREE_AM - 1, THREE_AM, 126001));
    TEST_ASSERT_TRUE(isDailyOtaDue(126002, THREE_AM, THREE_AM, 126001));
}

void test_semver_comparison() {
    TEST_ASSERT_TRUE(isNewerVersion("1.0.0", "1.0.1"));
    TEST_ASSERT_TRUE(isNewerVersion("1.0.0", "v1.1.0"));
    TEST_ASSERT_TRUE(isNewerVersion("v1.9.9", "v2.0.0"));
    TEST_ASSERT_TRUE(isNewerVersion("1.0.0-rc1", "1.0.0"));
    TEST_ASSERT_TRUE(isNewerVersion("0.0.0-dev", "v0.0.0"));
    TEST_ASSERT_TRUE(isNewerVersion("0.0.0-dev", "v1.0.0"));
    TEST_ASSERT_FALSE(isNewerVersion("1.0.0", "1.0.0-rc1"));
    TEST_ASSERT_FALSE(isNewerVersion("1.0.0", "1.0.0"));
    TEST_ASSERT_FALSE(isNewerVersion("1.2.0", "v1.1.9"));
    TEST_ASSERT_FALSE(isNewerVersion("1.0.0", "not-a-version"));
}

void test_dev_version() {
    TEST_ASSERT_TRUE(isDevVersion("0.0.0-dev"));
    TEST_ASSERT_TRUE(isDevVersion("v0.0.0-dev"));
    TEST_ASSERT_TRUE(isDevVersion("V0.0.0-dev"));
    TEST_ASSERT_TRUE(isDevVersion("1.2.3-dev"));
    TEST_ASSERT_TRUE(isDevVersion("0.0.0-dev.1"));
    TEST_ASSERT_TRUE(isDevVersion("0.0.0-dev+abc123"));
    TEST_ASSERT_FALSE(isDevVersion("1.0.0"));
    TEST_ASSERT_FALSE(isDevVersion("v1.0.0"));
    TEST_ASSERT_FALSE(isDevVersion("0.0.0"));
    TEST_ASSERT_FALSE(isDevVersion("1.0.0-rc1"));
    TEST_ASSERT_FALSE(isDevVersion("1.0.0-dev2"));
    TEST_ASSERT_FALSE(isDevVersion("not-a-version"));
    TEST_ASSERT_FALSE(isDevVersion(""));
}

void test_github_release_filter() {
    const std::string sample = R"({
        "url": "https://api.github.com/repos/JakobWonisch/OeffiDisplay/releases/1",
        "tag_name": "v1.2.0",
        "body": "Lots of markdown notes...",
        "assets": [
            {"name": "checksums.txt", "browser_download_url": "https://example.com/c.txt", "size": 100},
            {"name": "firmware.bin", "browser_download_url": "https://github.com/JakobWonisch/OeffiDisplay/releases/download/v1.2.0/firmware.bin", "size": 850000}
        ]
    })";
    JsonDocument filter = makeGitHubReleaseFilter();
    JsonDocument doc;
    TEST_ASSERT_TRUE(
        deserializeJson(doc, sample, DeserializationOption::Filter(filter)) ==
        DeserializationError::Ok);
    auto info = extractReleaseAsset(doc, "firmware.bin");
    TEST_ASSERT_TRUE(info.found);
    TEST_ASSERT_EQUAL_STRING("v1.2.0", info.tagName.c_str());
    TEST_ASSERT_EQUAL(850000, info.size);
    TEST_ASSERT_EQUAL_STRING(
        "https://github.com/JakobWonisch/OeffiDisplay/releases/download/v1.2.0/firmware.bin",
        info.downloadUrl.c_str());
}

void test_remote_config_json_roundtrip() {
    RemoteConfig cfg;
    cfg.stops = parseStopsQuery("433+276-1_4111-472-2");
    cfg.displayMode = DisplayMode::TwoLinesAllDepartures;
    cfg.displayRotation = 2;
    cfg.quietTime = {1380, 360, 20};
    cfg.fineRefreshSec = 15;

    std::string json = remoteConfigToJson(cfg);
    RemoteConfig defaults;
    RemoteConfig parsed;
    TEST_ASSERT_TRUE(remoteConfigFromJson(json, parsed, defaults));
    TEST_ASSERT_TRUE(parsed == cfg);

    // Partial/out-of-range JSON falls back to defaults and clamps safely
    RemoteConfig clamped;
    TEST_ASSERT_TRUE(remoteConfigFromJson(
        R"({"displayRotation":99,"quietTime":{"startMin":-5,"endMin":2000,"intervalMin":999},"fineRefreshSec":2})",
        clamped, defaults));
    TEST_ASSERT_EQUAL(defaults.displayRotation, clamped.displayRotation);
    TEST_ASSERT_EQUAL(0, clamped.quietTime.startMin);
    TEST_ASSERT_EQUAL(1439, clamped.quietTime.endMin);
    TEST_ASSERT_EQUAL(240, clamped.quietTime.intervalMin);
    TEST_ASSERT_EQUAL(5, clamped.fineRefreshSec);

    TEST_ASSERT_FALSE(remoteConfigFromJson("not-json", clamped, defaults));
    TEST_ASSERT_FALSE(remoteConfigFromJson("[]", clamped, defaults));
}

void test_uuid_and_url_derivation() {
    uint8_t raw[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0xFF, 0x77,
                       0xFF, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    std::string uuid = formatUuidV4(raw);
    TEST_ASSERT_EQUAL(36, uuid.size());
    TEST_ASSERT_TRUE(isValidUuid(uuid));
    // Version nibble must be 4, variant nibble must be 8..b
    TEST_ASSERT_EQUAL_CHAR('4', uuid[14]);
    TEST_ASSERT_TRUE(uuid[19] == '8' || uuid[19] == '9' || uuid[19] == 'a' || uuid[19] == 'b');
    TEST_ASSERT_FALSE(isValidUuid("not-a-uuid"));
    TEST_ASSERT_FALSE(isValidUuid("00112233-4455-4F77-8999-AABBCCDDEEFF"));

    uint8_t secret[4] = {0x0a, 0xbc, 0x00, 0xff};
    TEST_ASSERT_EQUAL_STRING("0abc00ff", formatHexBytes(secret, 4).c_str());

    TEST_ASSERT_EQUAL_STRING(
        ("https://beacon.example.com/v1/config?device=" + uuid).c_str(),
        deriveConfigApiUrl("https://beacon.example.com/v1/beacon", uuid).c_str());
    TEST_ASSERT_EQUAL_STRING(
        ("https://example.com/oeffi/v1/config?device=" + uuid).c_str(),
        deriveConfigApiUrl("https://example.com/oeffi/v1/beacon", uuid).c_str());
    TEST_ASSERT_EQUAL_STRING(
        ("https://beacon.example.com/v1/config?device=" + uuid).c_str(),
        deriveConfigApiUrl("https://beacon.example.com/v1/beacon/", uuid).c_str());
    TEST_ASSERT_EQUAL_STRING(
        ("https://beacon.example.com/v1/config?device=" + uuid).c_str(),
        deriveConfigApiUrl("https://beacon.example.com/", uuid).c_str());
    TEST_ASSERT_EQUAL_STRING("", deriveConfigApiUrl("", uuid).c_str());
    TEST_ASSERT_EQUAL_STRING("", deriveConfigApiUrl("https://beacon.example.com/v1/beacon", "bad").c_str());
}

void test_remote_config_sync_decisions_and_backoff() {
    RemoteConfig local;
    local.displayRotation = 1;
    RemoteConfig serverSame = local;
    RemoteConfig serverDiff = local;
    serverDiff.displayRotation = 3;

    // Clean local: 404 triggers registration upload
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::UploadLocalConfig),
        static_cast<int>(decideConfigSync(false, local, ServerConfigFetchStatus::NotFound, nullptr)));
    // Clean local: server differs -> apply server
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::ApplyServerConfig),
        static_cast<int>(decideConfigSync(false, local, ServerConfigFetchStatus::Ok, &serverDiff)));
    // Clean local: server matches -> no-op
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::NoOp),
        static_cast<int>(decideConfigSync(false, local, ServerConfigFetchStatus::Ok, &serverSame)));

    // Dirty local (local edit wins): server differs -> ignore server, retry upload with backoff
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::RetryUploadWithBackoff),
        static_cast<int>(decideConfigSync(true, local, ServerConfigFetchStatus::Ok, &serverDiff)));
    // Dirty local: server 404 or error -> retry upload with backoff
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::RetryUploadWithBackoff),
        static_cast<int>(decideConfigSync(true, local, ServerConfigFetchStatus::NotFound, nullptr)));
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::RetryUploadWithBackoff),
        static_cast<int>(decideConfigSync(true, local, ServerConfigFetchStatus::Error, nullptr)));
    // Dirty local: server matches local -> clear dirty, resume listening
    TEST_ASSERT_EQUAL(
        static_cast<int>(ConfigSyncDecision::ClearDirty),
        static_cast<int>(decideConfigSync(true, local, ServerConfigFetchStatus::Ok, &serverSame)));

    // Staggered backoff increases and caps
    TEST_ASSERT_TRUE(configSyncBackoffSec(0) < configSyncBackoffSec(1));
    TEST_ASSERT_TRUE(configSyncBackoffSec(1) < configSyncBackoffSec(2));
    TEST_ASSERT_EQUAL(configSyncBackoffSec(10), configSyncBackoffSec(50));
}

void test_derive_homebase_urls() {
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/beacon",
        deriveBeaconUrl("https://homebase.example.com").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/beacon",
        deriveBeaconUrl("https://homebase.example.com/").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/beacon",
        deriveBeaconUrl("https://homebase.example.com/v1/beacon").c_str());
    TEST_ASSERT_EQUAL_STRING("", deriveBeaconUrl("").c_str());

    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/heartbeat",
        deriveHeartbeatUrl("https://homebase.example.com").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/heartbeat",
        deriveHeartbeatUrl("https://homebase.example.com/").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/heartbeat",
        deriveHeartbeatUrl("https://homebase.example.com/v1/beacon").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/v1/heartbeat",
        deriveHeartbeatUrl("https://homebase.example.com/v1/beacon/").c_str());
    TEST_ASSERT_EQUAL_STRING(
        "https://homebase.example.com/heartbeat",
        deriveHeartbeatUrl("https://homebase.example.com/beacon").c_str());
    TEST_ASSERT_EQUAL_STRING("", deriveHeartbeatUrl("").c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_stops_query);
    RUN_TEST(test_stops_json_roundtrip);
    RUN_TEST(test_build_wiener_linien_url);
    RUN_TEST(test_wiener_linien_streaming_filter_parser);
    RUN_TEST(test_wiener_linien_rbl_platform_filtering);
    RUN_TEST(test_wiener_linien_deep_nesting);
    RUN_TEST(test_display_state_formatting_and_utf8);
    RUN_TEST(test_display_state_pagination);
    RUN_TEST(test_display_mode_strings);
    RUN_TEST(test_parse_display_rotation);
    RUN_TEST(test_display_state_one_line_mode);
    RUN_TEST(test_display_state_all_departures_mode);
    RUN_TEST(test_display_state_all_departures_departing_now);
    RUN_TEST(test_departure_rows);
    RUN_TEST(test_format_departure_row_minutes);
    RUN_TEST(test_cached_countdown_minutes);
    RUN_TEST(test_quiet_time);
    RUN_TEST(test_select_refresh_interval);
    RUN_TEST(test_daily_ota_due);
    RUN_TEST(test_semver_comparison);
    RUN_TEST(test_dev_version);
    RUN_TEST(test_github_release_filter);
    RUN_TEST(test_remote_config_json_roundtrip);
    RUN_TEST(test_uuid_and_url_derivation);
    RUN_TEST(test_remote_config_sync_decisions_and_backoff);
    RUN_TEST(test_derive_homebase_urls);
    return UNITY_END();
}
