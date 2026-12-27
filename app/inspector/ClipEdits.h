// The two questions every writer in the inspector asks about a selection.
//
// How an edit reaches every selected clip, and where on a clip a keyframe at
// the playhead would go. Free functions rather than members of the panel, so a
// group that has left EffectControls asks them the same way the panel does: a
// second copy of either is a second answer, and the first symptom of two
// answers drifting is a keyframe landing a frame off or one clip of five
// quietly left unchanged.
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/time/RationalTime.h"

namespace zaro::edit {
class CommandStack;
}

namespace zaro::app::inspector {

/// Builds the edit for one clip of a selection, handed its ids, or says there
/// is none to make. Handed the ids rather than the clip because most of these
/// read the clip's current state, and that state is different for each one.
using ClipEditBuilder = std::function<Result<edit::CommandPtr>(model::TrackId, model::ClipId)>;

/// Run an edit against every selected clip -- `primary` first, then `others`
/// -- as one undo step.
///
/// Merge keys cannot do this: they name what is being changed, so five clips
/// is five keys, and undoing a change to five clips a clip at a time is not
/// what anybody meant by it. A clip the edit does not apply to is skipped
/// rather than aborting the rest: a selection is not required to be uniform,
/// and one clip that cannot take a value is not a reason the other four should
/// not.
void applyToEach(model::Project& project, edit::CommandStack& commands,
                 const edit::ClipRef& primary, const std::vector<edit::ClipRef>& others,
                 const ClipEditBuilder& build);

/// The playhead in `clip`'s source time, or nothing when there is no clip or
/// the playhead is not over it.
///
/// A keyframe outside the clip's own range is unreachable and undeletable from
/// the panel, so the buttons that would create one are disabled there instead.
[[nodiscard]] std::optional<time::RationalTime> keyframeTime(const model::Clip* clip,
                                                             const time::RationalTime& position);

}  // namespace zaro::app::inspector
