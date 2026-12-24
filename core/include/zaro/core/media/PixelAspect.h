#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "zaro/core/time/Rational.h"

namespace zaro::media {

/// How many square pixels wide a picture is that a file stores `width` pixels
/// across, given the shape of those pixels.
///
/// Anamorphic footage stores a picture in pixels that are not square: HDV puts
/// a 1920-wide picture in 1440 pixels that are each 4/3 as wide as they are
/// tall, DV a 4:3 one in 720 narrow ones. Everything this program draws into
/// is square-pixel, so a picture is drawn at this width and its own height.
///
/// The height is the one kept, as everybody keeps it: a 1440x1080 HDV frame is
/// a 1920x1080 picture, not a 1440x810 one. Rounded to an even number, because
/// a size worked out from this can become a sequence's size, and the encoders
/// that sequence is delivered through refuse an odd width.
[[nodiscard]] inline std::int32_t squarePixelWidth(std::int32_t width,
                                                   const time::Rational& aspect) noexcept {
    if (width <= 0 || aspect.num() <= 0 || aspect.den() <= 0 || aspect.num() == aspect.den()) {
        return width;
    }
    const double wide = static_cast<double>(width) * static_cast<double>(aspect.num()) /
                        static_cast<double>(aspect.den());
    return std::max<std::int32_t>(2, static_cast<std::int32_t>(2 * std::llround(wide / 2.0)));
}

}  // namespace zaro::media
