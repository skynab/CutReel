#pragma once

#include <cstdint>
#include <string>

#include "zaro/core/Error.h"
#include "zaro/core/model/Caption.h"
#include "zaro/core/model/Graphic.h"
#include "zaro/core/render/RgbaImage.h"

namespace zaro::render {

/// Draws text into a frame.
///
/// An interface, because `core/` has no font engine and is not going to get
/// one: it links neither Qt nor FFmpeg, and text is exactly the kind of thing
/// that would drag a toolkit in through the back door. The implementation lives
/// in `platform/`, and anything that renders a sequence containing text has to
/// be given one.
///
/// **The font engine produces coverage, not colour.** An implementation renders
/// the glyphs as an alpha mask and this layer multiplies by the graphic's
/// colour in linear light. Asking the engine for coloured text and converting
/// the result from sRGB per pixel would convert the antialiased edges as if
/// they were colours, which is the reason text composited in a linear pipeline
/// so often comes out looking thin.
class TextRasterizer {
public:
    TextRasterizer() = default;
    TextRasterizer(const TextRasterizer&) = delete;
    TextRasterizer& operator=(const TextRasterizer&) = delete;
    TextRasterizer(TextRasterizer&&) = delete;
    TextRasterizer& operator=(TextRasterizer&&) = delete;
    virtual ~TextRasterizer() = default;

    /// Fill `coverage` -- a single-channel mask in the alpha of an RgbaImage,
    /// sized to the frame -- with the graphic's text laid out in its box.
    ///
    /// Only alpha is read by the caller. An implementation may leave the colour
    /// channels as it likes.
    [[nodiscard]] virtual Status renderCoverage(const model::Graphic& graphic,
                                                RgbaImage& coverage) = 0;
};

/// Draw a text graphic, given something that can rasterise glyphs.
///
/// Returns false when there is no rasteriser, which is not an error: a headless
/// tool that was never given one renders the rest of the sequence and leaves
/// the text out, which is visible and diagnosable. Silently drawing an empty
/// frame instead would look like a bug in the text.
///
/// `reveal` is how much of the line is shown, from none of it to all of it --
/// a typewriter. Applied by cutting the string before the glyphs are laid out
/// rather than by masking the picture afterwards, because those are different
/// pictures: a mask over centred text uncovers the middle of a line that is
/// already fully laid out, and what a typewriter does is put characters down
/// one at a time.
[[nodiscard]] bool drawText(const model::Graphic& graphic, TextRasterizer* rasterizer,
                            RgbaImage& out, double reveal = 1.0);

/// A title kept from one frame to the next while nothing about it changes.
///
/// Drawing a title is most of what one costs: the font engine paints a mask
/// the size of the frame, which is then copied and coloured a pixel at a time.
/// Measured on a 1080p export, that was 38 ms a frame against 12 ms to lay the
/// result over the picture. And a title stands still for nearly all the time it
/// is on screen. So the picture is kept with what it was drawn from, and handed
/// back as it is when the next frame asks for the same thing. A typewriter
/// reveal shows a character more every few frames and is drawn again on each of
/// those.
///
/// It owns the buffer it draws into. A cache over a buffer that anything else
/// may also write into is one stray write away from handing back a picture of
/// something else.
class TextLayer {
public:
    /// The graphic's text with `reveal` of it shown, laid out on a frame of
    /// this size. Null where `drawText` would be false: there is no
    /// rasteriser, or it failed.
    [[nodiscard]] const RgbaImage* draw(const model::Graphic& graphic, TextRasterizer* rasterizer,
                                        std::int32_t width, std::int32_t height,
                                        double reveal = 1.0);

private:
    RgbaImage image_;
    /// The graphic as it was drawn, the reveal already cut into its text, so
    /// two frames of a reveal that show the same characters match.
    model::Graphic drawnFrom_;
    const TextRasterizer* drawnBy_{nullptr};
    bool holds_{false};
};

/// The first `reveal` of a string, by characters rather than by bytes.
///
/// Exposed for the test, and because "how much of this text is that" is the
/// kind of arithmetic that is wrong in a way nobody sees until a title in a
/// language with multi-byte characters comes out cut in half.
[[nodiscard]] std::string revealedText(const std::string& text, double reveal);

/// The graphic a caption is drawn as, at a given frame size.
///
/// Built here rather than in each render graph, so the CPU and the GPU put
/// captions in the same place — which is the whole of what a burned-in caption
/// has to get right.
[[nodiscard]] model::Graphic captionGraphic(const model::CaptionStyle& style,
                                            const std::string& text, std::int32_t frameWidth,
                                            std::int32_t frameHeight);

}  // namespace zaro::render
