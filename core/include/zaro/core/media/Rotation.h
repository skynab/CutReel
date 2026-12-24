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

/// A picture as it is seen -- its size once stood up -- and the turn that
/// stands up the file it is stored in. What a stand-in for it, a proxy, is
/// shown as.
struct PictureShape {
    std::int32_t width{0};
    std::int32_t height{0};
    std::int32_t rotation{0};
};

/// The turn a stand-in for `picture` still owes it, beyond any of its own,
/// given the size the stand-in would be seen at by itself.
///
/// Proxies are made the right way up, but one made before they were holds its
/// original's pixels as they were stored -- on their side, for a phone's
/// portrait clip -- with no display matrix to say so. Nothing in the file says
/// when it was made, so it is told by its shape: the picture stands one way and
/// the stand-in the other, and the picture's own quarter turn is what tells
/// them apart. A half turn changes no shape, so an old proxy of a clip stored
/// upside down cannot be told from a new one and is taken as it is; so is a
/// square one. A picture with no quarter turn of its own owes none: a stand-in
/// the wrong shape for it is not this program's to guess about.
[[nodiscard]] constexpr std::int32_t owedTurn(const PictureShape& picture,
                                              std::int32_t standInWidth,
                                              std::int32_t standInHeight) noexcept {
    if (!isSideways(picture.rotation) || picture.width == picture.height ||
        standInWidth == standInHeight) {
        return 0;
    }
    const bool pictureWide = picture.width > picture.height;
    const bool standInWide = standInWidth > standInHeight;
    return pictureWide == standInWide ? 0 : quarterTurn(picture.rotation);
}

}  // namespace zaro::media
