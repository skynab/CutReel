#include "zaro/core/render/Compositing.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "zaro/core/Parallel.h"
#include "zaro/core/render/ShapeRaster.h"

namespace zaro::render {
namespace {

using model::BlendMode;
using model::Transform;

/// Blend one premultiplied source pixel onto one premultiplied destination.
Rgba blendPixel(const Rgba& source, const Rgba& destination, BlendMode mode) {
    const float inverseAlpha = 1.0F - source.a;
    switch (mode) {
        case BlendMode::Add:
            return Rgba{source.r + destination.r, source.g + destination.g,
                        source.b + destination.b,
                        std::min(1.0F, source.a + destination.a * inverseAlpha)};
        case BlendMode::Multiply:
            return Rgba{source.r * destination.r + destination.r * inverseAlpha,
                        source.g * destination.g + destination.g * inverseAlpha,
                        source.b * destination.b + destination.b * inverseAlpha,
                        source.a + destination.a * inverseAlpha};
        case BlendMode::Screen:
            return Rgba{source.r + destination.r - source.r * destination.r,
                        source.g + destination.g - source.g * destination.g,
                        source.b + destination.b - source.b * destination.b,
                        source.a + destination.a * inverseAlpha};
        case BlendMode::Normal:
        default:
            // Porter-Duff `over`. On premultiplied values this is a single
            // multiply-add per channel, which is the whole reason for
            // premultiplying.
            return Rgba{
                source.r + destination.r * inverseAlpha, source.g + destination.g * inverseAlpha,
                source.b + destination.b * inverseAlpha, source.a + destination.a * inverseAlpha};
    }
}

Rgba scaled(const Rgba& pixel, float factor) {
    return Rgba{pixel.r * factor, pixel.g * factor, pixel.b * factor, pixel.a * factor};
}

/// Everything one clip does to one pixel: key it, then grade it.
///
/// Un-premultiplied throughout, and multiplied back at the end. Grading the
/// premultiplied values directly would make the correction depend on how
/// transparent the pixel is, so a clip would grade differently in the middle of
/// a dissolve than either side of it -- and a key would find a different colour
/// there too.
///
/// The key runs first, and on the ungraded colour. A key is a measurement of
/// what the camera saw; running it after a grade would mean every adjustment to
/// the look silently moved the edges of the matte.
Rgba shaded(const Rgba& pixel, const ClipShading& shading) {
    if (pixel.a <= 0.0001F) {
        return pixel;
    }
    const float inverse = 1.0F / pixel.a;
    float r = pixel.r * inverse;
    float g = pixel.g * inverse;
    float b = pixel.b * inverse;

    float alpha = pixel.a;
    if (shading.keying()) {
        const float matte = keyMatte(*shading.keyer, r, g, b);
        if (shading.keyer->showMatte) {
            // The matte itself, opaque, so a hole in it is visible against
            // whatever is underneath rather than being one.
            return Rgba{matte * pixel.a, matte * pixel.a, matte * pixel.a, pixel.a};
        }
        suppressSpill(*shading.keyer, r, g, b);
        alpha *= matte;
        if (alpha <= 0.0001F) {
            return Rgba{0.0F, 0.0F, 0.0F, 0.0F};
        }
    }

    if (shading.grade != nullptr || shading.source != nullptr || shading.sourceLut != nullptr) {
        // A file's own grade is reason enough to run the chain even when the
        // clip asks for nothing of its own: the picture still has to arrive
        // graded, and an ungraded clip over graded media is not "no grade".
        static constexpr GradeConstants kUntouched{};
        gradePixel(shading.grade != nullptr ? *shading.grade : kUntouched, r, g, b, shading.curves,
                   shading.secondary, shading.lut, shading.lutAmount, shading.hue, shading.source,
                   shading.sourceLut, shading.sourceLutAmount);
    }
    return Rgba{r * alpha, g * alpha, b * alpha, alpha};
}

}  // namespace

void drawOver(const RgbaImage& source, RgbaImage& destination, double opacity, BlendMode blend,
              const ClipShading& shading) {
    if (!source.isValid() || !destination.isValid()) {
        return;
    }
    const auto alpha = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
    if (alpha <= 0.0F) {
        return;
    }

    const std::int32_t width = std::min(source.width(), destination.width());
    const std::int32_t height = std::min(source.height(), destination.height());

    parallelRows(height, rowsWorthAPiece(width), [&](std::int32_t first, std::int32_t last) {
        for (std::int32_t y = first; y < last; ++y) {
            const Rgba* in = source.row(y);
            Rgba* out = destination.row(y);
            for (std::int32_t x = 0; x < width; ++x) {
                // Opacity scales a premultiplied pixel uniformly, colour and
                // coverage together; that is what keeps a fade linear.
                const Rgba corrected =
                    shading.grade != nullptr || shading.keying() ? shaded(in[x], shading) : in[x];
                // Applied here rather than to the source: a mask is in output
                // coordinates, because where a clip shows through is a fact about
                // the screen and not about the picture being drawn.
                // Brightness, not coverage: a vignette darkens the corners, it
                // does not make them transparent, so what is underneath must not
                // show through them.
                Rgba shadedPixel = corrected;
                if (shading.vignetting()) {
                    const float gain = vignetteGain(*shading.vignette, destination.width(),
                                                    destination.height(), x, y);
                    shadedPixel.r *= gain;
                    shadedPixel.g *= gain;
                    shadedPixel.b *= gain;
                }

                float coverage = alpha;
                if (shading.masking()) {
                    coverage *= maskCoverage(*shading.mask, destination.width(),
                                             destination.height(), x, y);
                }
                if (shading.wiping()) {
                    coverage *= maskCoverage(*shading.wipe, destination.width(),
                                             destination.height(), x, y);
                }
                if (shading.pathMasking()) {
                    coverage *= shading.pathAt(x, y);
                }
                out[x] = blendPixel(coverage == 1.0F ? shadedPixel : scaled(shadedPixel, coverage),
                                    out[x], blend);
            }
        }
    });
}

void drawTransformed(const RgbaImage& source, RgbaImage& destination, const Transform& transform,
                     BlendMode blend, const ClipShading& shading) {
    if (!source.isValid() || !destination.isValid()) {
        return;
    }
    if (transform.isIdentity() && source.width() == destination.width() &&
        source.height() == destination.height()) {
        drawOver(source, destination, 1.0, blend, shading);
        return;
    }

    const auto opacity = static_cast<float>(std::clamp(transform.opacity, 0.0, 1.0));
    if (opacity <= 0.0F) {
        return;
    }
    if (transform.scaleX == 0.0 || transform.scaleY == 0.0) {
        return;
    }

    // The part of the source the crop keeps, in source pixels. Percentages of
    // each side, so the same crop describes the same picture whether the
    // original or a smaller proxy is being read -- see model::Transform.
    //
    // Tested against the sample point rather than applied to the image, because
    // that is what the shader does: it discards fragments whose texture
    // coordinate falls outside the same rectangle, and the two are compared
    // frame for frame.
    const double keepLeft = source.width() * std::clamp(transform.cropLeft, 0.0, 100.0) / 100.0;
    const double keepRight =
        source.width() * (1.0 - (std::clamp(transform.cropRight, 0.0, 100.0) / 100.0));
    const double keepTop = source.height() * std::clamp(transform.cropTop, 0.0, 100.0) / 100.0;
    const double keepBottom =
        source.height() * (1.0 - (std::clamp(transform.cropBottom, 0.0, 100.0) / 100.0));
    if (keepLeft >= keepRight || keepTop >= keepBottom) {
        return;  // cropped away to nothing; there is no picture left to draw
    }
    const bool cropped = transform.isCropped();

    const double radians = transform.rotationDegrees * std::acos(-1.0) / 180.0;
    const double cosine = std::cos(radians);
    const double sine = std::sin(radians);

    const double sourceCentreX = source.width() * 0.5;
    const double sourceCentreY = source.height() * 0.5;
    const double destinationCentreX = destination.width() * 0.5;
    const double destinationCentreY = destination.height() * 0.5;

    // Forward transform is: translate by -anchor, scale, rotate, translate by
    // position. This is its inverse, applied per destination pixel.
    const double inverseScaleX = 1.0 / transform.scaleX;
    const double inverseScaleY = 1.0 / transform.scaleY;

    parallelRows(
        destination.height(), rowsWorthAPiece(destination.width()),
        [&](std::int32_t first, std::int32_t last) {
            for (std::int32_t y = first; y < last; ++y) {
                Rgba* out = destination.row(y);
                for (std::int32_t x = 0; x < destination.width(); ++x) {
                    // Sample at pixel centres so a 1:1 transform is an exact copy
                    // rather than a half-pixel blur.
                    const double dx = (x + 0.5) - destinationCentreX - transform.positionX;
                    const double dy = (y + 0.5) - destinationCentreY - transform.positionY;

                    const double unrotatedX = dx * cosine + dy * sine;
                    const double unrotatedY = -dx * sine + dy * cosine;

                    const double sourceX =
                        unrotatedX * inverseScaleX + transform.anchorX + sourceCentreX;
                    const double sourceY =
                        unrotatedY * inverseScaleY + transform.anchorY + sourceCentreY;

                    if (cropped && (sourceX < keepLeft || sourceX >= keepRight ||
                                    sourceY < keepTop || sourceY >= keepBottom)) {
                        continue;  // outside the crop is transparent, like outside the source
                    }

                    Rgba sample = source.sampleBilinear(static_cast<float>(sourceX - 0.5),
                                                        static_cast<float>(sourceY - 0.5));
                    if (sample.a <= 0.0F && sample.r == 0.0F && sample.g == 0.0F &&
                        sample.b == 0.0F) {
                        continue;
                    }
                    if (shading.grade != nullptr || shading.keying()) {
                        // Keyed after the sample rather than before it, which is what
                        // the shader does -- it keys what comes back from the texture
                        // unit. Keying first would mean a scaled clip was keyed at a
                        // different resolution than it is drawn at, and the two paths
                        // would disagree along every edge.
                        sample = shaded(sample, shading);
                    }
                    if (shading.vignetting()) {
                        const float gain = vignetteGain(*shading.vignette, destination.width(),
                                                        destination.height(), x, y);
                        sample.r *= gain;
                        sample.g *= gain;
                        sample.b *= gain;
                    }
                    float coverage = opacity;
                    if (shading.masking()) {
                        coverage *= maskCoverage(*shading.mask, destination.width(),
                                                 destination.height(), x, y);
                    }
                    if (shading.wiping()) {
                        coverage *= maskCoverage(*shading.wipe, destination.width(),
                                                 destination.height(), x, y);
                    }
                    if (shading.pathMasking()) {
                        coverage *= shading.pathAt(x, y);
                    }
                    if (coverage <= 0.0F) {
                        continue;
                    }
                    out[x] = blendPixel(coverage == 1.0F ? sample : scaled(sample, coverage),
                                        out[x], blend);
                }
            }
        });
}

}  // namespace zaro::render
