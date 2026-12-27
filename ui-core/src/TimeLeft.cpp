#include "zaro/ui/TimeLeft.h"

#include <algorithm>
#include <cmath>

namespace zaro::ui {

std::optional<std::string> timeLeft(double elapsedSeconds, double progress) {
    // Not a number in either is "too little to go on" too: every comparison
    // with one is false, so it would otherwise fall through to the arithmetic.
    if (!(elapsedSeconds > 0.5) || !(progress > 0.01)) {
        return std::nullopt;
    }
    const double remaining = elapsedSeconds * (1.0 - std::min(progress, 1.0)) / progress;
    if (remaining < 5.0) {
        return std::string{"a few seconds left"};
    }
    // Up, so the count never promises sooner than the rate says -- less a hair,
    // so that thirty seconds worked out as 30.000000000000007 is still "30 s".
    const auto seconds = static_cast<long long>(std::ceil((remaining / 5.0) - 1e-9)) * 5;
    if (seconds < 60) {
        return std::to_string(seconds) + " s left";
    }
    const auto minutes = std::max(1LL, std::llround(remaining / 60.0));
    if (minutes < 60) {
        return std::to_string(minutes) + " min left";
    }
    const long long hours = minutes / 60;
    const long long rest = minutes % 60;
    std::string text = std::to_string(hours) + " h";
    if (rest > 0) {
        text += " " + std::to_string(rest) + " min";
    }
    return text + " left";
}

}  // namespace zaro::ui
