#pragma once

#include <cstdint>

#include "zaro/core/Error.h"
#include "zaro/core/media/VideoFrame.h"
#include "zaro/core/render/RgbaImage.h"

namespace zaro::render {

/// Conversion between tagged source frames and the linear working space.
///
/// Symmetric by construction: whatever curve and matrix a frame is tagged with
/// are inverted on the way in and reapplied on the way out, so a clip that
/// passes through untouched comes back bit-identical. See docs/adr/0005.

/// Decode a source frame into scene-linear premultiplied RGBA.
///
/// Fully opaque: source video has no alpha channel, so alpha is 1 everywhere
/// and premultiplication is a no-op at this stage. It stops being a no-op the
/// moment anything is scaled, rotated or faded.
[[nodiscard]] Status toLinear(const media::VideoFrame& source, RgbaImage& out);

/// Encode the working space back to 8-bit display-referred RGB.
///
/// Values outside [0,1] are clipped, which is the correct behaviour for an
/// 8-bit deliverable and the wrong one for a grading pipeline; tone mapping
/// belongs in a node, not in the encoder.
///
/// Where the frame is not fully covered, this is the picture over black: the
/// premultiplied colour as it stands, the same pixels the same graphic gives
/// laid over a black solid. A half-covered white is the grey of linear 0.5,
/// not white.
[[nodiscard]] Status toDisplayRgb24(
    const RgbaImage& source, std::uint8_t* destination, std::int32_t strideBytes,
    media::TransferFunction transfer = media::TransferFunction::BT709);

/// The same, with the coverage kept: 8-bit RGBA, straight alpha.
///
/// For delivering a graphic over nothing -- a title, a lower third, a logo --
/// which is the one case where compositing it onto black at the encoder throws
/// away the only thing that made it worth exporting separately.
///
/// The alpha is straight rather than premultiplied, and linear rather than
/// curved: coverage is not a light level, so the transfer function has no
/// business on it, and every format that carries an alpha channel expects it
/// straight. Fully covered pixels come out exactly as `toDisplayRgb24` gives
/// them, so a graphic delivered both ways agrees wherever it is solid.
[[nodiscard]] Status toDisplayRgba32(
    const RgbaImage& source, std::uint8_t* destination, std::int32_t strideBytes,
    media::TransferFunction transfer = media::TransferFunction::BT709);

/// The same two at 16 bits a channel, in the machine's own byte order: for a
/// file that holds more than 8 bits -- ProRes, a 10-bit movie, a 16-bit PNG
/// or TIFF -- which the working space has always had and the 8-bit forms throw
/// away. Each value is the 8-bit one measured on a finer rule: 0 to 65535 for
/// 0 to 255, so the two agree to the nearest 8-bit step. `strideBytes` is in
/// bytes, as for the others.
[[nodiscard]] Status toDisplayRgb48(
    const RgbaImage& source, std::uint16_t* destination, std::int32_t strideBytes,
    media::TransferFunction transfer = media::TransferFunction::BT709);
[[nodiscard]] Status toDisplayRgba64(
    const RgbaImage& source, std::uint16_t* destination, std::int32_t strideBytes,
    media::TransferFunction transfer = media::TransferFunction::BT709);

/// The scalar conversions, exposed for testing and for the shader ports to
/// check themselves against.
[[nodiscard]] float toLinearScalar(float encoded, media::TransferFunction transfer);
[[nodiscard]] float fromLinearScalar(float linear, media::TransferFunction transfer);

/// Whether this build can handle a frame's tags at all. HDR transfer curves are
/// recognised and rejected rather than silently treated as Rec.709, which would
/// look catastrophic instead of subtly wrong.
[[nodiscard]] bool isSupported(const media::ColorInfo& color);

}  // namespace zaro::render
