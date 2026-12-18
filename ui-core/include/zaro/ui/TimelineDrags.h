// What the timeline's smaller drags come to: a keyframe, a point on the gain
// line, a slip, one edge of a transition, and the rubber band.
//
// Moving, trimming and duplicating clips are in ClipDrag.h. Like those, the
// panel keeps the pointer -- turning it into a time or a level, and snapping,
// which draws a guide as a side effect -- and these answer what the result
// means for the sequence, where that can be tested without a window.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Clip.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/model/Sequence.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/core/time/TimeRange.h"
#include "zaro/ui/TimelineLayout.h"

namespace zaro::ui {

/// Where a keyframe dragged to `when` on the timeline lands, in the clip's
/// un-remapped source time: the coordinates keyframes are placed in, so the
/// ones a drag of one has to speak.
///
/// `when` is held to the clip's own frames first. A keyframe outside the clip's
/// range is unreachable: nothing samples the curve there, so it could never be
/// grabbed again or seen to do anything.
[[nodiscard]] time::RationalTime keyframeTimeAt(const model::Clip& clip,
                                                const time::RationalTime& when);

/// The edit dragging `clip`'s gain line to `gainDb` makes, at `sourceTime`.
///
/// A clip that already has a gain curve gets a keyframe set there. One that
/// has not gets its plain gain changed instead, its pan kept: nudging the
/// overall level of a clip should not, on its own, turn it into an animated
/// one. NotFound when the clip is not in the sequence.
[[nodiscard]] Result<edit::CommandPtr> gainEdit(model::Project& project, model::SequenceId sequence,
                                                const edit::ClipRef& clip,
                                                const time::RationalTime& sourceTime,
                                                double gainDb);

/// The edit a slip of `clip` makes once the pointer has moved `moved` along the
/// timeline.
///
/// The content moves with the pointer, so dragging right shows *earlier*
/// source: the picture is the half of the gesture somebody is watching.
/// InvalidData until the pointer has moved a whole frame. The caller keeps
/// measuring from where it last applied one, so a slow drag accumulates rather
/// than being rounded away one move at a time.
[[nodiscard]] Result<edit::CommandPtr> slipEdit(model::Project& project, model::SequenceId sequence,
                                                const edit::ClipRef& clip,
                                                const time::RationalTime& moved);

/// The span a transition covers once its `edge` is dragged to `wanted`: the in
/// edge moves its start, the out edge its end, and the other stays put.
///
/// Nothing when that would leave the span no frames, or when it is where it
/// already was. Either way there is nothing to ask for. Whether the span fits
/// its cut and the clips' handles is the edit's question, not this one's.
[[nodiscard]] std::optional<time::TimeRange> transitionRangeAt(const time::TimeRange& range,
                                                               edit::Edge edge,
                                                               const time::RationalTime& wanted);

/// The selection a rubber band from (x0, y0) to (x1, y1) leaves: every clip it
/// touches, in place of `current`, or after it when `adding` (Shift).
///
/// A clip already selected keeps its place rather than appearing twice, so a
/// Shift band never changes which clip is the primary -- the first entry,
/// which is what the inspector shows.
[[nodiscard]] std::vector<edit::ClipRef> bandSelection(const model::Sequence& sequence,
                                                       const TimelineLayout& layout,
                                                       const std::vector<edit::ClipRef>& current,
                                                       std::int32_t x0, std::int32_t y0,
                                                       std::int32_t x1, std::int32_t y1,
                                                       bool adding);

}  // namespace zaro::ui
