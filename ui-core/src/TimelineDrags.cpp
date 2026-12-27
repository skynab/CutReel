#include "zaro/ui/TimelineDrags.h"

#include <algorithm>

#include "zaro/core/model/Animation.h"

namespace zaro::ui {

time::RationalTime keyframeTimeAt(const model::Clip& clip, const time::RationalTime& when) {
    const time::RationalTime lastFrame =
        clip.endExclusive() - time::RationalTime{1, clip.start().rate()};
    // Not std::clamp: a clip with no frames would hand it a ceiling below its
    // floor, which is undefined rather than merely wrong.
    const time::RationalTime held = std::max(clip.start(), std::min(when, lastFrame));
    return clip.baseSourceTimeAt(held);
}

Result<edit::CommandPtr> gainEdit(model::Project& project, model::SequenceId sequence,
                                  const edit::ClipRef& clip, const time::RationalTime& sourceTime,
                                  double gainDb) {
    const model::Sequence* seq = project.findSequence(sequence);
    const model::Track* track = seq != nullptr ? seq->findTrack(clip.track) : nullptr;
    const model::Clip* found = track != nullptr ? track->find(clip.clip) : nullptr;
    if (found == nullptr) {
        return Error{ErrorCode::NotFound, "the clip whose gain is being dragged is not there"};
    }
    const edit::EditTarget target{sequence, clip.track};
    if (found->animation.find(model::Param::GainDb) != nullptr) {
        return edit::makeSetKeyframe(project, target, clip.clip, model::Param::GainDb, sourceTime,
                                     gainDb);
    }
    return edit::makeSetClipAudio(project, target, clip.clip, gainDb, found->pan);
}

Result<edit::CommandPtr> slipEdit(model::Project& project, model::SequenceId sequence,
                                  const edit::ClipRef& clip, const time::RationalTime& moved) {
    if (moved.frames() == 0) {
        return Error{ErrorCode::InvalidData, "the pointer has not moved a whole frame"};
    }
    return edit::makeSlip(project, {sequence, clip.track}, clip.clip, -moved);
}

std::optional<time::TimeRange> transitionRangeAt(const time::TimeRange& range, edit::Edge edge,
                                                 const time::RationalTime& wanted) {
    const time::TimeRange moved = edge == edit::Edge::In
                                      ? time::TimeRange::fromStartEnd(wanted, range.endExclusive())
                                      : time::TimeRange::fromStartEnd(range.start(), wanted);
    if (moved.duration().frames() <= 0 || moved == range) {
        return std::nullopt;
    }
    return moved;
}

std::vector<edit::ClipRef> bandSelection(const model::Sequence& sequence,
                                         const TimelineLayout& layout,
                                         const std::vector<edit::ClipRef>& current, std::int32_t x0,
                                         std::int32_t y0, std::int32_t x1, std::int32_t y1,
                                         bool adding) {
    std::vector<edit::ClipRef> out;
    if (adding) {
        out = current;
    }
    for (const auto& hit : layout.hitTestRect(sequence, x0, y0, x1, y1)) {
        const bool had = std::any_of(out.begin(), out.end(), [&hit](const edit::ClipRef& ref) {
            return ref.clip == hit.clip;
        });
        if (!had) {
            out.push_back(edit::ClipRef{hit.track, hit.clip});
        }
    }
    return out;
}

}  // namespace zaro::ui
