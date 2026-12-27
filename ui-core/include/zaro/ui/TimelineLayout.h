#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "zaro/core/model/Sequence.h"
#include "zaro/core/time/RationalTime.h"

namespace zaro::ui {

/// The geometry of a timeline: where a time lands in pixels, where a track
/// lands in rows, and what is under the pointer.
///
/// Deliberately free of any toolkit. A timeline's hard parts are arithmetic --
/// zoom that keeps the right frame under the cursor, hit-testing that
/// distinguishes a clip's body from its edges, culling that keeps painting
/// proportional to what is visible rather than to how long the sequence is --
/// and all of it is testable without a window. The widget on top is then mostly
/// painting.
class TimelineLayout {
public:
    struct Metrics {
        /// Zoom. The one number that everything else is derived from.
        double pixelsPerSecond{120.0};
        std::int32_t videoTrackHeight{62};
        std::int32_t audioTrackHeight{48};
        std::int32_t trackGap{1};
        std::int32_t rulerHeight{26};
        /// Width of the track headers, to the left of the time area.
        ///
        /// Wide enough for the names this application gives tracks itself. The
        /// header spends a badge column on the left and three control buttons
        /// on the right, which left about fifty pixels in the middle for the
        /// name -- so a new project elided its own default "Dialogue" to
        /// "Dialog…" while the header still had free space in it.
        std::int32_t headerWidth{170};
        /// How close to a clip edge counts as grabbing the edge rather than the
        /// body. Generous, because a trim handle that needs pixel accuracy is
        /// one nobody uses.
        std::int32_t edgeGrabPixels{6};
        /// How close to a transition's edge counts as grabbing it. A pixel
        /// narrower than a clip's, and not capped the way a clip's is: a span
        /// has no body that needs keeping clear, since pressing the middle of
        /// one picks it rather than moving it.
        std::int32_t transitionGrabPixels{5};
        /// How far from a cut, a marker or the playhead an edit still snaps to
        /// it. In pixels, so the reach in time shrinks as the view zooms in --
        /// which is what makes snapping feel helpful rather than obstructive.
        std::int32_t snapPixels{10};
    };

    TimelineLayout() = default;
    explicit TimelineLayout(Metrics metrics) : metrics_{metrics} {}

    [[nodiscard]] const Metrics& metrics() const noexcept { return metrics_; }
    void setMetrics(const Metrics& metrics) { metrics_ = metrics; }

    // --- Row heights --------------------------------------------------------

    /// Give one row a height of its own, in place of its kind's default.
    ///
    /// Per track rather than per kind, and kept here rather than in `Metrics`
    /// for that reason: two rows of the same kind may be different heights,
    /// which is what makes room for a tall row on the shot being worked on
    /// while everything else stays out of the way.
    void setTrackHeight(model::TrackId track, std::int32_t height);
    /// Forget one override, or all of them: the rows go back to their kind's
    /// default height.
    void clearTrackHeight(model::TrackId track);
    void clearTrackHeights();
    /// The height this track's row is drawn at -- its own if it has one, and
    /// its kind's otherwise.
    [[nodiscard]] std::int32_t heightOf(model::TrackId track, model::TrackKind kind) const;

    /// Leftmost visible time. Never negative: scrolling before the start of the
    /// sequence shows nothing useful and makes every coordinate signed.
    [[nodiscard]] const time::RationalTime& scroll() const noexcept { return scroll_; }
    void setScroll(const time::RationalTime& start);

    void setViewportSize(std::int32_t width, std::int32_t height);
    [[nodiscard]] std::int32_t viewportWidth() const noexcept { return viewportWidth_; }
    [[nodiscard]] std::int32_t viewportHeight() const noexcept { return viewportHeight_; }

    /// Width of the area that shows time, excluding the headers.
    [[nodiscard]] std::int32_t contentWidth() const noexcept {
        return std::max(0, viewportWidth_ - metrics_.headerWidth);
    }

    // --- Time and pixels ----------------------------------------------------

    /// Widget x for a timeline time, including the header offset.
    [[nodiscard]] double xForTime(const time::RationalTime& t) const;
    /// The time at a widget x. Clamped at zero.
    [[nodiscard]] time::RationalTime timeForX(double x, const time::Rational& frameRate) const;

    /// The frame nearest a widget x, rather than the one it is standing in.
    ///
    /// `timeForX` floors, because a pixel is inside a frame for that frame's
    /// whole width and hit-testing has to agree with that. Aiming is the other
    /// question: a pointer a hair to the left of an edit point is inside the
    /// frame *before* it, and measuring from that frame's start says the hand
    /// is up to a whole frame further away than it is. Anything asking "what is
    /// this pointer near" -- snapping, above all -- wants this one.
    [[nodiscard]] time::RationalTime nearestTimeForX(double x,
                                                     const time::Rational& frameRate) const;

    /// How far an edit may be from something, in time, and still snap to it:
    /// `Metrics::snapPixels` at the current zoom.
    [[nodiscard]] time::RationalTime snapRadius(const time::Rational& frameRate) const;

    /// The span currently on screen. What painting and hit-testing iterate
    /// over, so that a four-hour sequence costs the same to draw as a
    /// four-minute one.
    [[nodiscard]] time::TimeRange visibleRange(const time::Rational& frameRate) const;

    /// Zoom by `factor`, keeping whatever time is under `anchorX` in place.
    /// Anchoring on the pointer is what makes zooming feel like the timeline is
    /// being pulled rather than jumping.
    void zoomBy(double factor, double anchorX, const time::Rational& frameRate);

    /// Fit `duration` into the viewport, with a little air at the end.
    void zoomToFit(const time::RationalTime& duration);

    // --- Rows ---------------------------------------------------------------

    struct Row {
        model::TrackId track;
        model::TrackKind kind{model::TrackKind::Video};
        std::int32_t top{0};
        std::int32_t height{0};
        /// Index within its own kind: 0 is V1, or A1.
        std::int32_t index{0};
    };

    /// Video above, audio below, with V1 immediately above A1 -- the
    /// arrangement every editor expects, and the reason video rows are laid out
    /// bottom-up while audio rows are laid out top-down.
    [[nodiscard]] std::vector<Row> rows(const model::Sequence& sequence) const;
    [[nodiscard]] std::optional<Row> rowAt(const model::Sequence& sequence, std::int32_t y) const;

    /// Total height the tracks need, for scrollbar range.
    [[nodiscard]] std::int32_t contentHeight(const model::Sequence& sequence) const;

    /// Where the sound block starts: the bottom edge of the picture rows, or
    /// the ruler's when there are none. With `past`, the bottom edge of every
    /// row instead -- the empty space under the last sound row, which is where
    /// a new one would open.
    ///
    /// Measured off the rows rather than multiplied out of a height: rows may
    /// be any height, and two of the same kind need not match.
    [[nodiscard]] std::int32_t soundBlockTop(const model::Sequence& sequence,
                                             bool past = false) const;

    // --- Hit testing --------------------------------------------------------

    enum class Part { Body, InEdge, OutEdge };

    struct Hit {
        model::TrackId track;
        model::ClipId clip;
        Part part{Part::Body};
    };

    /// What is under a widget point, if anything. Points over the headers or
    /// the ruler are not hits.
    [[nodiscard]] std::optional<Hit> hitTest(const model::Sequence& sequence, std::int32_t x,
                                             std::int32_t y) const;

    /// Every clip inside a rectangle, for rubber-band selection.
    ///
    /// A clip counts if it overlaps at all rather than only if it is wholly
    /// enclosed: dragging a band across a timeline is a gesture at the scale of
    /// the whole track, and requiring full containment means the long clip you
    /// were obviously pointing at is the one thing left out.
    [[nodiscard]] std::vector<Hit> hitTestRect(const model::Sequence& sequence, std::int32_t x0,
                                               std::int32_t y0, std::int32_t x1,
                                               std::int32_t y1) const;

    // --- Transitions ---------------------------------------------------------

    struct TransitionHit {
        model::TrackId track;
        model::TransitionId transition;
        /// `InEdge` for the span's start, `OutEdge` for its end, and `Body`
        /// for anywhere in between.
        Part part{Part::Body};
    };

    /// The transition edge under a point, if there is one that can be pulled.
    ///
    /// A fade has one edge that can be pulled and one that is pinned to the
    /// end of the clip it fades at: a fade out is pinned at the clip's end and
    /// pulled from its start, and a fade in is the other way about. Offering
    /// the pinned one would be offering a drag the edit then refuses, which
    /// reads as the timeline having stopped responding.
    ///
    /// Meant to be asked before `hitTest`: a dissolve is drawn across the cut
    /// between two clips, so its edges sit on top of clip bodies, and a
    /// clip-first test would never let one be grabbed.
    [[nodiscard]] std::optional<TransitionHit> hitTestTransitionEdge(
        const model::Sequence& sequence, std::int32_t x, std::int32_t y) const;

    /// The transition whose body is under a point, if there is one.
    ///
    /// The box the timeline draws for it, so what is pressed is what is seen --
    /// including the two-pixel floor a span squeezed to nothing is given,
    /// which is the only thing left to aim at once it is that narrow. Meant to
    /// be asked after the edges, which win, and before the clips, for the
    /// reason the edges are.
    [[nodiscard]] std::optional<TransitionHit> hitTestTransition(const model::Sequence& sequence,
                                                                 std::int32_t x,
                                                                 std::int32_t y) const;

    // --- Keyframes ----------------------------------------------------------

    /// The lane along the bottom of a clip where keyframes are drawn.
    ///
    /// Along the bottom rather than across the middle: the middle is where the
    /// clip's name and its waveform go, and a diamond on top of a waveform is
    /// unreadable in both directions.
    [[nodiscard]] std::int32_t keyframeLaneHeight() const noexcept;

    struct KeyframeHit {
        model::TrackId track;
        model::ClipId clip;
        /// In the clip's source time, which is where the model keeps it.
        time::RationalTime time;
    };

    /// The keyframe under a point, if the point is in a clip's keyframe lane.
    ///
    /// One hit per *instant*, not per parameter: eight parameters keyed
    /// together are drawn as one diamond, because they are one decision and
    /// because eight stacked diamonds in a lane six pixels tall are one
    /// diamond that cannot be aimed at.
    [[nodiscard]] std::optional<KeyframeHit> hitTestKeyframe(const model::Sequence& sequence,
                                                             std::int32_t x, std::int32_t y) const;

    /// Every instant at which this clip has a keyframe, in source time, sorted.
    [[nodiscard]] static std::vector<time::RationalTime> keyframeTimes(const model::Clip& clip);

    // --- The audio gain line -------------------------------------------------

    /// The decibel range the gain line spans, top to bottom of its band. A
    /// fader nobody would ride past +12 or below -24 is not a range worth
    /// reaching further than, and clamping here is what keeps a keyframe set
    /// from the Effects panel, outside it, from drawing a line that has run
    /// off the clip.
    static constexpr double kGainLineMinDb = -24.0;
    static constexpr double kGainLineMaxDb = 12.0;

    /// Where the gain line's band sits inside a clip's row, in pixels down
    /// from the row's own top: below the strip and the name, above the
    /// keyframe lane -- the same margins the waveform is drawn inside, so the
    /// two share one picture instead of drifting apart if either one's
    /// margins change on their own.
    [[nodiscard]] std::pair<double, double> gainLineBand(std::int32_t rowHeight) const noexcept;

    /// The y a gain lands at, within a clip's row.
    [[nodiscard]] double yForGainDb(double gainDb, std::int32_t rowTop,
                                    std::int32_t rowHeight) const noexcept;
    /// The gain a y within a clip's row means, clamped to the line's range.
    [[nodiscard]] double gainDbForY(double y, std::int32_t rowTop,
                                    std::int32_t rowHeight) const noexcept;

    struct GainPointHit {
        model::TrackId track;
        model::ClipId clip;
        /// An existing keyframe's time, in source time -- or, when none is
        /// close enough, the time under the pointer, for a drag that will add
        /// one there.
        time::RationalTime time;
        bool existing{false};
    };

    /// The gain line's point nearest a press: an existing keyframe close
    /// enough in time to mean it, or the line itself, so a drag started here
    /// can add a keyframe where none exists yet. Audio clips only, and only
    /// within a few pixels of the curve -- a press elsewhere on the clip is a
    /// move, not a nudge to the gain.
    [[nodiscard]] std::optional<GainPointHit> hitTestGainPoint(const model::Sequence& sequence,
                                                               std::int32_t x,
                                                               std::int32_t y) const;

    /// Whether a point is in the ruler, where dragging scrubs the playhead.
    [[nodiscard]] bool isInRuler(std::int32_t x, std::int32_t y) const;
    /// Whether a point is over the track headers.
    [[nodiscard]] bool isInHeaders(std::int32_t x) const;

    /// A sensible tick interval for the ruler at the current zoom: the finest
    /// division that still leaves labels readable.
    [[nodiscard]] time::RationalTime rulerStep(const time::Rational& frameRate) const;

    /// What the ruler writes under the tick at `at`.
    ///
    /// The format follows the tick spacing rather than only the length of the
    /// cut. `rulerStep` hands back halves, fifths and tenths of a second, and
    /// single frames when the zoom allows -- so a label that stopped at whole
    /// seconds printed the same text under two, five or twenty-five ticks in a
    /// row, which is a ruler that has spent its width repeating itself.
    ///
    /// `withHours` adds the hours field, for a cut long enough that minutes
    /// alone would label 05:00 twice. Drop-frame numbering is taken from the
    /// rate, so the separator says which it is.
    [[nodiscard]] std::string rulerLabel(const time::RationalTime& at, bool withHours) const;

private:
    Metrics metrics_{};
    /// Rows given a height of their own. Absent means "whatever the kind says",
    /// so a sequence nobody has resized costs nothing to lay out.
    std::map<model::TrackId, std::int32_t> heights_;
    time::RationalTime scroll_{};
    std::int32_t viewportWidth_{0};
    std::int32_t viewportHeight_{0};
};

}  // namespace zaro::ui
