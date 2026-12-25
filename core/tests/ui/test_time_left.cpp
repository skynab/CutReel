#include <limits>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "zaro/ui/TimeLeft.h"

using zaro::ui::timeLeft;

namespace {

/// A job that has run `elapsed` seconds of a `total`-second whole, at a steady
/// rate: its progress is the share of the time already spent.
std::optional<std::string> partWay(double elapsed, double total) {
    return timeLeft(elapsed, elapsed / total);
}

}  // namespace

TEST_CASE("Time left says nothing until there is something to go on", "[timeleft]") {
    CHECK_FALSE(timeLeft(0.0, 0.5).has_value());
    CHECK_FALSE(timeLeft(0.4, 0.5).has_value());   // under half a second in
    CHECK_FALSE(timeLeft(30.0, 0.0).has_value());  // nothing done yet
    CHECK_FALSE(timeLeft(30.0, 0.01).has_value());
    CHECK_FALSE(timeLeft(std::numeric_limits<double>::quiet_NaN(), 0.5).has_value());
    CHECK_FALSE(timeLeft(30.0, std::numeric_limits<double>::quiet_NaN()).has_value());
    CHECK(timeLeft(0.6, 0.02).has_value());
}

// The case that was wrong: a short render read "1 min left" from 8% to 100%,
// because the minutes were rounded and floored at one.
TEST_CASE("A short render counts down in seconds", "[timeleft]") {
    CHECK(partWay(10.0, 90.0) == "1 min left");  // 80 s: more than a minute is minutes
    CHECK(partWay(35.0, 90.0) == "55 s left");
    CHECK(partWay(45.0, 90.0) == "45 s left");
    CHECK(partWay(60.0, 90.0) == "30 s left");
    CHECK(partWay(70.0, 90.0) == "20 s left");
    CHECK(partWay(84.0, 90.0) == "10 s left");           // 6 s, rounded up
    CHECK(partWay(86.0, 90.0) == "a few seconds left");  // 4 s: under five, no count
    CHECK(partWay(89.0, 90.0) == "a few seconds left");
    CHECK(timeLeft(90.0, 1.0) == "a few seconds left");

    // Rounded up to the next five, never down: 41 seconds is "45 s".
    CHECK(partWay(49.0, 90.0) == "45 s left");
    CHECK(partWay(30.0, 42.0) == "15 s left");
}

TEST_CASE("Time left changes from seconds to minutes at a minute", "[timeleft]") {
    CHECK(partWay(10.0, 66.0) == "1 min left");  // 56 s rounds up to 60: never "60 s"
    CHECK(partWay(10.0, 64.0) == "55 s left");
    CHECK(partWay(10.0, 110.0) == "2 min left");  // 100 s, to the nearest minute
    CHECK(partWay(60.0, 300.0) == "4 min left");
    CHECK(partWay(60.0, 3600.0) == "59 min left");
}

TEST_CASE("A long render says hours and minutes", "[timeleft]") {
    CHECK(partWay(60.0, 3660.0) == "1 h left");
    CHECK(partWay(60.0, 3960.0) == "1 h 5 min left");
    CHECK(partWay(600.0, 9600.0) == "2 h 30 min left");
}

TEST_CASE("Time left past the end is the end", "[timeleft]") {
    // A frame count that overshoots its total must not count backwards.
    CHECK(timeLeft(90.0, 1.2) == "a few seconds left");
}
