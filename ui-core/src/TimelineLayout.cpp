#include "zaro/ui/TimelineLayout.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "zaro/core/time/Timecode.h"

namespace zaro::ui {
namespace {

/// Zoom bounds. The lower one keeps a four-hour sequence from collapsing into
/// nothing; the upper one stops a single frame filling the screen, past which
/// scrolling becomes useless.
constexpr double kMinPixelsPerSecond = 0.05;
constexpr double kMaxPixelsPerSecond = 40000.0;

/// The ruler ladder, in seconds. A step is chosen by finding the first one wide
/// enough that its labels do not collide.
constexpr std::array<double, 16> kStepSeconds{
    1.0 / 60.0, 1.0 / 24.0, 0.1,  0.2,  0.5,   1.0,   2.0,   5.0,
    10.0,       15.0,       30.0, 60.0, 120.0, 300.0, 600.0, 1800.0,
};

constexpr double kMinimumStepPixels = 90.0;

}  // namespace

void TimelineLayout::setScroll(const time::RationalTime& start) {
    // Never negative. Scrolling before zero shows nothing useful and makes
    // every derived coordinate signed for no benefit.
    scroll_ = start.frames() < 0 ? time::RationalTime{0, start.rate()} : start;
}

void TimelineLayout::setViewportSize(std::int32_t width, std::int32_t height) {
    viewportWidth_ = std::max(0, width);
    viewportHeight_ = std::max(0, height);
}

double TimelineLayout::xForTime(const time::RationalTime& t) const {
    const double seconds = (t - scroll_).toSecondsDouble();
    return metrics_.headerWidth + seconds * metrics_.pixelsPerSecond;
}

time::RationalTime TimelineLayout::timeForX(double x, const time::Rational& frameRate) const {
    const double seconds = (x - metrics_.headerWidth) / metrics_.pixelsPerSecond;

    // Floor, not round. A pixel sits *inside* a frame for that frame's whole
    // width; rounding to nearest names the next frame from halfway across, so a
    // click near the right edge of a clip resolves past its exclusive end and
    // hits nothing. The playback clock has exactly the same requirement, for
    // exactly the same reason.
    const std::int64_t frames = (time::Rational::approximate(seconds) * frameRate).floorToInt();
    const time::RationalTime result =
        scroll_.rescaledTo(frameRate) + time::RationalTime{frames, frameRate};
    return result.frames() < 0 ? time::RationalTime{0, frameRate} : result;
}

time::TimeRange TimelineLayout::visibleRange(const time::Rational& frameRate) const {
    const time::RationalTime start = scroll_.rescaledTo(frameRate);
    const double seconds = contentWidth() / metrics_.pixelsPerSecond;

    // Ceiling, because this is a culling range: a frame only half on screen
    // still has to be painted, and under-covering by half a frame leaves a
    // sliver of the timeline blank at the right edge.
    std::int64_t frames = (time::Rational::approximate(seconds) * frameRate).ceilToInt();
    // Always at least one frame, so a zero-width viewport still produces a
    // range that callers can reason about rather than an empty one.
    frames = std::max<std::int64_t>(1, frames);
    const time::RationalTime duration{frames, frameRate};
    return time::TimeRange{start, duration};
}

time::RationalTime TimelineLayout::nearestTimeForX(double x,
                                                   const time::Rational& frameRate) const {
    // Half a frame further along, then floored: the frame boundary the pointer
    // is closest to, using the flooring that everything else in this class
    // agrees on rather than a second rounding rule of its own.
    const double halfFrame =
        frameRate.toDouble() > 0.0 ? metrics_.pixelsPerSecond / frameRate.toDouble() * 0.5 : 0.0;
    return timeForX(x + halfFrame, frameRate);
}

time::RationalTime TimelineLayout::snapRadius(const time::Rational& frameRate) const {
    const double seconds = metrics_.snapPixels / metrics_.pixelsPerSecond;
    return time::RationalTime::fromSeconds(time::Rational::approximate(seconds), frameRate);
}

void TimelineLayout::zoomBy(double factor, double anchorX, const time::Rational& frameRate) {
    if (factor <= 0.0) {
        return;
    }
    // Whatever is under the pointer stays under the pointer. Without this,
    // zooming walks the timeline sideways and every adjustment needs a
    // corrective scroll.
    const time::RationalTime anchorTime = timeForX(anchorX, frameRate);

    const double wanted = metrics_.pixelsPerSecond * factor;
    metrics_.pixelsPerSecond = std::clamp(wanted, kMinPixelsPerSecond, kMaxPixelsPerSecond);

    const double anchorOffsetSeconds = (anchorX - metrics_.headerWidth) / metrics_.pixelsPerSecond;
    const time::RationalTime newScroll =
        anchorTime - time::RationalTime::fromSeconds(
                         time::Rational::approximate(anchorOffsetSeconds), frameRate);
    setScroll(newScroll);
}

void TimelineLayout::zoomToFit(const time::RationalTime& duration) {
    const double seconds = duration.toSecondsDouble();
    if (seconds <= 0.0 || contentWidth() <= 0) {
        return;
    }
    // A little air at the end, so the last clip does not sit flush against the
    // edge of the panel.
    metrics_.pixelsPerSecond =
        std::clamp(contentWidth() / (seconds * 1.04), kMinPixelsPerSecond, kMaxPixelsPerSecond);
    scroll_ = time::RationalTime{0, duration.rate()};
}

void TimelineLayout::setTrackHeight(model::TrackId track, std::int32_t height) {
    if (track.isValid()) {
        heights_[track] = height;
    }
}

void TimelineLayout::clearTrackHeight(model::TrackId track) {
    heights_.erase(track);
}

void TimelineLayout::clearTrackHeights() {
    heights_.clear();
}

std::int32_t TimelineLayout::heightOf(model::TrackId track, model::TrackKind kind) const {
    const auto found = heights_.find(track);
    if (found != heights_.end()) {
        return found->second;
    }
    return kind == model::TrackKind::Audio ? metrics_.audioTrackHeight : metrics_.videoTrackHeight;
}

std::vector<TimelineLayout::Row> TimelineLayout::rows(const model::Sequence& sequence) const {
    std::vector<Row> out;
    const auto& videoTracks = sequence.videoTracks();
    const auto& audioTracks = sequence.audioTracks();
    out.reserve(videoTracks.size() + audioTracks.size());

    // Where the sound block starts, which is everything the picture rows take
    // together. Measured rather than multiplied out: rows may be different
    // heights from one another.
    std::int32_t audioTop = metrics_.rulerHeight;
    for (const model::Track& track : videoTracks) {
        audioTop += heightOf(track.id(), model::TrackKind::Video) + metrics_.trackGap;
    }

    // Video stacks upward: V1 sits at the bottom of the video block, directly
    // above A1. Higher video tracks composite over lower ones and are drawn
    // above them, which is the arrangement every editor expects. Laid out from
    // V1's bottom edge upwards for that reason -- it is the edge that stays put
    // when a row above it changes height.
    std::int32_t bottom = audioTop - metrics_.trackGap;
    for (std::size_t i = 0; i < videoTracks.size(); ++i) {
        Row row;
        row.track = videoTracks[i].id();
        row.kind = model::TrackKind::Video;
        row.index = static_cast<std::int32_t>(i);
        row.height = heightOf(row.track, model::TrackKind::Video);
        row.top = bottom - row.height;
        bottom = row.top - metrics_.trackGap;
        out.push_back(row);
    }

    std::int32_t top = audioTop;
    for (std::size_t i = 0; i < audioTracks.size(); ++i) {
        Row row;
        row.track = audioTracks[i].id();
        row.kind = model::TrackKind::Audio;
        row.index = static_cast<std::int32_t>(i);
        row.height = heightOf(row.track, model::TrackKind::Audio);
        row.top = top;
        top += row.height + metrics_.trackGap;
        out.push_back(row);
    }
    return out;
}

std::optional<TimelineLayout::Row> TimelineLayout::rowAt(const model::Sequence& sequence,
                                                         std::int32_t y) const {
    for (const Row& row : rows(sequence)) {
        if (y >= row.top && y < row.top + row.height) {
            return row;
        }
    }
    return std::nullopt;
}

std::int32_t TimelineLayout::contentHeight(const model::Sequence& sequence) const {
    std::int32_t total = metrics_.rulerHeight;
    for (const auto* tracks : {&sequence.videoTracks(), &sequence.audioTracks()}) {
        for (const model::Track& track : *tracks) {
            total += heightOf(track.id(), track.kind()) + metrics_.trackGap;
        }
    }
    return total;
}

std::int32_t TimelineLayout::soundBlockTop(const model::Sequence& sequence, bool past) const {
    // The bottom edge of everything above: the picture rows for the top of the
    // sound block, and every row for the empty space past the last of them.
    std::int32_t edge = metrics_.rulerHeight;
    for (const Row& row : rows(sequence)) {
        if (past || row.kind == model::TrackKind::Video) {
            edge = std::max(edge, row.top + row.height + metrics_.trackGap);
        }
    }
    return edge;
}

bool TimelineLayout::isInHeaders(std::int32_t x) const {
    return x < metrics_.headerWidth;
}

bool TimelineLayout::isInRuler(std::int32_t x, std::int32_t y) const {
    return !isInHeaders(x) && y >= 0 && y < metrics_.rulerHeight;
}

std::optional<TimelineLayout::Hit> TimelineLayout::hitTest(const model::Sequence& sequence,
                                                           std::int32_t x, std::int32_t y) const {
    if (isInHeaders(x) || isInRuler(x, y)) {
        return std::nullopt;
    }
    const auto row = rowAt(sequence, y);
    if (!row) {
        return std::nullopt;
    }
    const model::Track* track = sequence.findTrack(row->track);
    if (track == nullptr) {
        return std::nullopt;
    }

    const model::Clip* clip = track->clipAt(timeForX(x, sequence.frameRate()));
    if (clip == nullptr) {
        return std::nullopt;
    }

    Hit hit;
    hit.track = row->track;
    hit.clip = clip->id;

    // Edges win over the body, and are measured in pixels rather than in time:
    // a trim handle has to stay the same size to the hand however far the
    // timeline is zoomed in.
    const double startX = xForTime(clip->start());
    const double endX = xForTime(clip->endExclusive());
    const double tolerance = metrics_.edgeGrabPixels;

    // The two grab zones must never meet. On a clip only a few pixels wide they
    // otherwise cover the whole thing, and it becomes impossible to select or
    // drag -- every click is a trim. Capping each zone at a third of the width
    // guarantees the middle third is always body.
    const double width = endX - startX;
    const double effective = std::min(tolerance, std::max(0.0, (width - 1.0) / 3.0));

    if (x - startX <= effective) {
        hit.part = Part::InEdge;
    } else if (endX - x <= effective) {
        hit.part = Part::OutEdge;
    } else {
        hit.part = Part::Body;
    }
    return hit;
}

std::vector<TimelineLayout::Hit> TimelineLayout::hitTestRect(const model::Sequence& sequence,
                                                             std::int32_t x0, std::int32_t y0,
                                                             std::int32_t x1,
                                                             std::int32_t y1) const {
    std::vector<Hit> hits;

    // Dragged in any direction.
    const std::int32_t left = std::min(x0, x1);
    const std::int32_t right = std::max(x0, x1);
    const std::int32_t top = std::min(y0, y1);
    const std::int32_t bottom = std::max(y0, y1);

    // A band that never leaves the track headers is not a selection gesture.
    // Clamping it to the content area instead would turn it into a one-frame
    // span at time zero and select whatever happens to start there.
    if (right < metrics_.headerWidth) {
        return hits;
    }

    const time::Rational& rate = sequence.frameRate();
    const time::TimeRange span = time::TimeRange::fromStartEnd(
        timeForX(std::max(left, metrics_.headerWidth), rate),
        timeForX(std::max(right, metrics_.headerWidth), rate) + time::RationalTime{1, rate});

    for (const Row& row : rows(sequence)) {
        // Rows the band touches at all, not only those it covers.
        if (row.top + row.height <= top || row.top >= bottom) {
            continue;
        }
        const model::Track* track = sequence.findTrack(row.track);
        if (track == nullptr) {
            continue;
        }
        for (const model::Clip* clip : track->clipsIn(span)) {
            hits.push_back(Hit{row.track, clip->id, Part::Body});
        }
    }
    return hits;
}

std::optional<TimelineLayout::TransitionHit> TimelineLayout::hitTestTransitionEdge(
    const model::Sequence& sequence, std::int32_t x, std::int32_t y) const {
    if (isInHeaders(x)) {
        return std::nullopt;
    }
    const auto row = rowAt(sequence, y);
    const model::Track* track = row ? sequence.findTrack(row->track) : nullptr;
    if (track == nullptr) {
        return std::nullopt;
    }
    const double grab = metrics_.transitionGrabPixels;
    for (const model::Transition& transition : track->transitions()) {
        const double startX = xForTime(transition.range.start());
        const double endX = xForTime(transition.range.endExclusive());
        const bool startGrabs = !transition.isFadeIn();
        const bool endGrabs = !transition.isFadeOut();
        // The end first. On a dissolve squeezed down to a couple of pixels both
        // edges are under the pointer at once, and the end is the one somebody
        // dragging a fade out is reaching for.
        if (endGrabs && std::fabs(static_cast<double>(x) - endX) <= grab) {
            return TransitionHit{row->track, transition.id, Part::OutEdge};
        }
        if (startGrabs && std::fabs(static_cast<double>(x) - startX) <= grab) {
            return TransitionHit{row->track, transition.id, Part::InEdge};
        }
    }
    return std::nullopt;
}

std::optional<TimelineLayout::TransitionHit> TimelineLayout::hitTestTransition(
    const model::Sequence& sequence, std::int32_t x, std::int32_t y) const {
    if (isInHeaders(x)) {
        return std::nullopt;
    }
    const auto row = rowAt(sequence, y);
    const model::Track* track = row ? sequence.findTrack(row->track) : nullptr;
    if (track == nullptr) {
        return std::nullopt;
    }
    for (const model::Transition& transition : track->transitions()) {
        const double startX = xForTime(transition.range.start());
        const double endX = xForTime(transition.range.endExclusive());
        if (static_cast<double>(x) >= startX &&
            static_cast<double>(x) < std::max(startX + 2.0, endX)) {
            return TransitionHit{row->track, transition.id, Part::Body};
        }
    }
    return std::nullopt;
}

std::int32_t TimelineLayout::keyframeLaneHeight() const noexcept {
    // A fixed fraction of the track, floored so it does not vanish on a short
    // track and capped so it does not eat a tall one.
    return std::clamp(metrics_.audioTrackHeight / 4, 6, 14);
}

std::vector<time::RationalTime> TimelineLayout::keyframeTimes(const model::Clip& clip) {
    std::vector<time::RationalTime> times;
    for (const auto& [param, curve] : clip.animation) {
        for (const model::Keyframe& key : curve.keyframes()) {
            times.push_back(key.time);
        }
    }
    // Effects keep their curves themselves, so the lane has to ask them too. A
    // keyframe somebody set and cannot see is one they will set again.
    for (const model::Effect& effect : clip.effects) {
        for (const auto& [param, curve] : effect.animation) {
            for (const model::Keyframe& key : curve.keyframes()) {
                times.push_back(key.time);
            }
        }
    }
    // Parameters keyed together land on the same instant, and that instant is
    // one diamond.
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    return times;
}

std::optional<TimelineLayout::KeyframeHit> TimelineLayout::hitTestKeyframe(
    const model::Sequence& sequence, std::int32_t x, std::int32_t y) const {
    if (isInHeaders(x) || isInRuler(x, y)) {
        return std::nullopt;
    }
    const auto row = rowAt(sequence, y);
    if (!row) {
        return std::nullopt;
    }
    const std::int32_t laneTop = row->top + row->height - keyframeLaneHeight();
    if (y < laneTop) {
        return std::nullopt;
    }
    const model::Track* track = sequence.findTrack(row->track);
    if (track == nullptr) {
        return std::nullopt;
    }

    // Half a diamond either side, so a keyframe can be grabbed by aiming at it
    // rather than at the single pixel it sits on.
    const std::int32_t reach = keyframeLaneHeight();
    for (const model::Clip& clip : track->clips()) {
        if (clip.animation.empty()) {
            continue;
        }
        std::optional<KeyframeHit> best;
        std::int32_t bestDistance = reach + 1;
        for (const time::RationalTime& at : keyframeTimes(clip)) {
            const auto centre =
                static_cast<std::int32_t>(std::llround(xForTime(clip.timelineTimeOf(at))));
            const std::int32_t distance = std::abs(centre - x);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = KeyframeHit{track->id(), clip.id, at};
            }
        }
        if (best) {
            return best;
        }
    }
    return std::nullopt;
}

std::pair<double, double> TimelineLayout::gainLineBand(std::int32_t rowHeight) const noexcept {
    // The same margins the waveform is drawn inside: below the strip and the
    // name, above the keyframe lane.
    const double top = 12.0;
    const double bottom = static_cast<double>(rowHeight) - 2.0 - keyframeLaneHeight();
    return {top, std::max(top + 4.0, bottom)};
}

double TimelineLayout::yForGainDb(double gainDb, std::int32_t rowTop,
                                  std::int32_t rowHeight) const noexcept {
    const auto [top, bottom] = gainLineBand(rowHeight);
    const double clamped = std::clamp(gainDb, kGainLineMinDb, kGainLineMaxDb);
    const double fraction = (clamped - kGainLineMinDb) / (kGainLineMaxDb - kGainLineMinDb);
    // High gain draws near the top of the band, so the line rises the way a
    // fader does.
    return static_cast<double>(rowTop) + bottom - fraction * (bottom - top);
}

double TimelineLayout::gainDbForY(double y, std::int32_t rowTop,
                                  std::int32_t rowHeight) const noexcept {
    const auto [top, bottom] = gainLineBand(rowHeight);
    const double local = std::clamp(y - static_cast<double>(rowTop), top, bottom);
    const double fraction = (bottom - local) / (bottom - top);
    return kGainLineMinDb + fraction * (kGainLineMaxDb - kGainLineMinDb);
}

std::optional<TimelineLayout::GainPointHit> TimelineLayout::hitTestGainPoint(
    const model::Sequence& sequence, std::int32_t x, std::int32_t y) const {
    if (isInHeaders(x) || isInRuler(x, y)) {
        return std::nullopt;
    }
    const auto row = rowAt(sequence, y);
    if (!row || row->kind != model::TrackKind::Audio) {
        return std::nullopt;
    }
    const model::Track* track = sequence.findTrack(row->track);
    if (track == nullptr) {
        return std::nullopt;
    }

    const time::RationalTime timelineTime = timeForX(x, sequence.frameRate());
    // Vertically, a thin line: this is the tolerance that decides whether a
    // press is aimed at the gain line at all, and it has to lose to an
    // ordinary press on the clip body most of the time or nudging the volume
    // stops being possible to move the clip -- the line sits close to the
    // clip's own vertical centre at 0dB, which is also where a hand aiming to
    // drag the clip naturally lands. Horizontally, once the line is what is
    // meant, an existing point is forgiven a few more pixels: it is a small
    // target set deliberately, and it should be findable again without
    // pixel-perfect aim.
    constexpr std::int32_t kLineReach = 3;
    constexpr std::int32_t kPointReach = 6;
    for (const model::Clip& clip : track->clips()) {
        if (!clip.timelineRange.contains(timelineTime)) {
            continue;
        }
        // Found the clip under the pointer; there is only one at any given x,
        // so whether or not it is close enough to the line, nothing else on
        // this track can be the answer.
        const double lineY = yForGainDb(clip.gainDbAt(timelineTime), row->top, row->height);
        if (std::abs(static_cast<double>(y) - lineY) > static_cast<double>(kLineReach)) {
            return std::nullopt;
        }

        // An existing keyframe close by in time wins over adding a new one --
        // aiming near a point you already placed should pick it up rather
        // than plant a second one beside it.
        if (const model::Curve* curve = clip.animation.find(model::Param::GainDb);
            curve != nullptr) {
            const time::RationalTime* nearest = nullptr;
            std::int32_t bestDistance = kPointReach + 1;
            for (const model::Keyframe& key : curve->keyframes()) {
                const auto centre = static_cast<std::int32_t>(
                    std::llround(xForTime(clip.timelineTimeOf(key.time))));
                const std::int32_t distance = std::abs(centre - x);
                if (distance <= kPointReach && distance < bestDistance) {
                    bestDistance = distance;
                    nearest = &key.time;
                }
            }
            if (nearest != nullptr) {
                return GainPointHit{track->id(), clip.id, *nearest, true};
            }
        }
        return GainPointHit{track->id(), clip.id, clip.baseSourceTimeAt(timelineTime), false};
    }
    return std::nullopt;
}

time::RationalTime TimelineLayout::rulerStep(const time::Rational& frameRate) const {
    const double frameSeconds = frameRate.isPositive() ? 1.0 / frameRate.toDouble() : 1.0 / 25.0;

    // A single frame, when there is room for it. At that zoom the ruler is
    // counting frames and anything coarser is unhelpful.
    if (frameSeconds * metrics_.pixelsPerSecond >= kMinimumStepPixels) {
        return time::RationalTime{1, frameRate};
    }
    for (const double step : kStepSeconds) {
        if (step >= frameSeconds && step * metrics_.pixelsPerSecond >= kMinimumStepPixels) {
            return time::RationalTime::fromSeconds(time::Rational::approximate(step), frameRate);
        }
    }
    return time::RationalTime::fromSeconds(time::Rational::approximate(kStepSeconds.back()),
                                           frameRate);
}

std::string TimelineLayout::rulerLabel(const time::RationalTime& at, bool withHours) const {
    const time::Rational& rate = at.rate();
    const bool dropFrame = time::supportsDropFrame(rate);
    const time::Timecode code = time::timecodeFromFrames(at.frames(), rate, dropFrame);

    // Frames only when the ticks are closer together than a second. Otherwise
    // every label would carry ":00", which is two characters of nothing on
    // every tick of the common case.
    const std::int64_t framesPerSecond =
        time::RationalTime::fromSeconds(time::Rational{1, 1}, rate).frames();
    const time::RationalTime step = rulerStep(rate);
    const bool withFrames =
        step.frames() > 0 && framesPerSecond > 0 && step.frames() < framesPerSecond;

    std::array<char, 32> buffer{};
    int written = 0;
    if (withHours && withFrames) {
        written = std::snprintf(buffer.data(), buffer.size(), "%d:%02d:%02d%c%02d", code.hours,
                                code.minutes, code.seconds, dropFrame ? ';' : ':', code.frames);
    } else if (withHours) {
        written = std::snprintf(buffer.data(), buffer.size(), "%d:%02d:%02d", code.hours,
                                code.minutes, code.seconds);
    } else if (withFrames) {
        written = std::snprintf(buffer.data(), buffer.size(), "%02d:%02d%c%02d", code.minutes,
                                code.seconds, dropFrame ? ';' : ':', code.frames);
    } else {
        written =
            std::snprintf(buffer.data(), buffer.size(), "%02d:%02d", code.minutes, code.seconds);
    }
    if (written <= 0) {
        return {};
    }
    return std::string{buffer.data(), static_cast<std::size_t>(written)};
}

}  // namespace zaro::ui
