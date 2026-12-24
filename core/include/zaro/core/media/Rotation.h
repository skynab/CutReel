#pragma once

#include <cstdint>

namespace zaro::media {

/// A file's display rotation as one this program draws: the nearest quarter
/// turn clockwise, so 0, 90, 180 or 270.
///
/// Phones store portrait video sideways -- the sensor's way up -- with a
/// display matrix beside it saying how far to turn it, and that matrix is the
/// only thing that says the picture is portrait at all. Quarter turns are all
/// a camera writes, and the only turns that keep a picture's pixels on a grid;
/// anything in between is rounded to the nearest one.
[[nodiscard]] constexpr std::int32_t quarterTurn(std::int32_t clockwiseDegrees) noexcept {
    std::int32_t degrees = clockwiseDegrees % 360;
    if (degrees < 0) {
        degrees += 360;
    }
    return (((degrees + 45) / 90) % 4) * 90;
}

/// Whether a rotation stands the picture on its side, swapping its width and
/// height.
[[nodiscard]] constexpr bool isSideways(std::int32_t clockwiseDegrees) noexcept {
    const std::int32_t turn = quarterTurn(clockwiseDegrees);
    return turn == 90 || turn == 270;
}

}  // namespace zaro::media
