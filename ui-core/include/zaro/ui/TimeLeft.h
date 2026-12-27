// How long a job has left, said the way a person reads it at a glance.
//
// The render queue's cards carry this. It is arithmetic and wording, with no
// widget in it, so it lives here where it can be tested without a window.
#pragma once

#include <optional>
#include <string>

namespace zaro::ui {

/// What is left of a job that has run `elapsedSeconds` and done `progress`
/// (0..1) of its work: "a few seconds left", "35 s left", "4 min left",
/// "1 h 5 min left". Nothing while there is too little to go on -- under half
/// a second in, or under one percent done -- since an estimate from the first
/// frames is mostly the cost of starting.
///
/// The rate so far is the only evidence there is, so the estimate is that rate
/// carried to the end. Under a minute it counts in seconds, rounded up to the
/// next five, and under five seconds it stops counting: a render with forty
/// seconds to go is not "1 min left", which is what every short render used to
/// say from start to finish.
[[nodiscard]] std::optional<std::string> timeLeft(double elapsedSeconds, double progress);

}  // namespace zaro::ui
