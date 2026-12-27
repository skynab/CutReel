// What dragging a clip -- its body or one of its edges -- comes to.
//
// The panel turns the pointer into a time and snaps it, which needs the panel:
// the guide it draws at whatever the time latched onto is a side effect of
// asking. What that time then means -- which row the clip may go to, which
// clips come along with it, and which edit the gesture turns into when the
// button comes up -- is a question about the sequence and the selection, and
// is answered here, where it can be tested without a window or a drag.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/model/Sequence.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/ui/TimelineLayout.h"

namespace zaro::ui {

/// Where the clip being dragged would land.
///
/// A proposal, not an edit. A move clears whatever it lands on -- that is what
/// makes it a move and not a swap -- so performing one per mouse-move would cut
/// every clip the pointer merely travelled over. The panel draws this while the
/// button is down and makes the edit from it on the way up.
struct MoveTarget {
    /// The row it would land on: the row it came from, unless the pointer
    /// reached another one it may go to.
    model::TrackId track;
    /// Where it would start.
    time::RationalTime start{};
    /// How far it would move, which is what anything linked to it or selected
    /// with it shifts by.
    time::RationalTime delta{};
};

/// Where `dragged` lands when the pointer is at height `y` and asks for it to
/// start at `start`.
///
/// `start` is already snapped by the caller, and is clamped here to the start
/// of the sequence. The row is the one under the pointer when that is a row of
/// the clip's own kind and is not locked: picture to picture and sound to
/// sound, since a sound clip on a picture row would draw as an empty block and
/// show nothing. A drag that wanders across that line, or over a locked row,
/// keeps the clip on the row it came from rather than refusing to move it.
///
/// `wholeSet` -- several clips selected -- keeps it on its own row whatever the
/// pointer is over. Moving a set between rows is a different question, which
/// row each of them lands on, and one this gesture has no way to ask.
///
/// Empty when `dragged` is not in `sequence`.
[[nodiscard]] std::optional<MoveTarget> moveTargetAt(const model::Sequence& sequence,
                                                     const TimelineLayout& layout,
                                                     const edit::ClipRef& dragged, bool wholeSet,
                                                     std::int32_t y,
                                                     const time::RationalTime& start);

/// Whether letting go at `target` would change anything: a different row, or a
/// different start. When it would not, the pointer moved and the clip did not,
/// and there is nothing to draw and nothing to do.
[[nodiscard]] bool moves(const edit::ClipRef& dragged, const MoveTarget& target) noexcept;

/// The edit letting go of `dragged` at `target` makes.
///
/// A set moves as a set, by however far the dragged clip moved, and stays on
/// its own rows. A single clip moves to `target`, and anything linked to it
/// stays on its own row and follows the same shift in time, which is what
/// `edit::makeMove` does with a link group: sound follows picture rather than
/// joining it. Check `moves` first; a target that changes nothing is not an
/// edit, and is refused here as one.
[[nodiscard]] Result<edit::CommandPtr> moveEdit(model::Project& project, model::SequenceId sequence,
                                                const std::vector<edit::ClipRef>& selection,
                                                const edit::ClipRef& dragged,
                                                const MoveTarget& target);

/// Everything a gesture on `selection` acts on: the selection, plus anything
/// linked to any of it, each clip once.
///
/// A drag already carries a link group with it -- that is how sound follows
/// picture -- so a duplicate has to as well, or Alt-dragging a take would leave
/// a copy of the picture with no sound under it. Partners on locked rows are
/// left out, the same way an edit skips them: a partner that cannot be written
/// is not a reason to refuse the rest.
[[nodiscard]] std::vector<edit::ClipRef> withLinkedPartners(
    const model::Sequence& sequence, const std::vector<edit::ClipRef>& selection);

/// Copies of `clips`, placed where letting go of `dragged` at `target` puts
/// them, ready for `edit::makePasteClips`.
///
/// Every copy gets a fresh id from `project`, and links are remapped rather
/// than reused: the copied picture and its copied sound are linked to each
/// other, not to the pair they came from, which would make one link group of
/// four clips that all move together. The same rule paste follows. Only
/// `dragged` may change rows; the others are carried along by the same shift in
/// time and stay where they are. A copy that would start before the sequence
/// does is left out.
///
/// Empty when `target` changes nothing -- a duplicate landing exactly on its
/// original would overwrite it, which is a way of deleting a clip by copying
/// it -- or when `dragged` is not in the sequence.
[[nodiscard]] std::vector<edit::PastedClip> duplicatesAt(model::Project& project,
                                                         model::SequenceId sequence,
                                                         const std::vector<edit::ClipRef>& clips,
                                                         const edit::ClipRef& dragged,
                                                         const MoveTarget& target);

/// Where `edge` of `clip` is on the timeline: its start for the in edge, the
/// frame after its last for the out edge. Empty when there is no such clip.
[[nodiscard]] std::optional<time::RationalTime> edgeAt(const model::Sequence& sequence,
                                                       const edit::ClipRef& clip, edit::Edge edge);

/// The edit dragging `edge` of `dragged` by `delta` makes.
///
/// A set is trimmed as a set: dragging the edge of one of four selected titles
/// is a request about the four. A ripple trim stays a single-clip gesture,
/// because rippling closes the gap behind the edge by shifting everything after
/// it, and several clips rippling at once is not one shift -- each would move
/// the ground the next is measured against, and no order is the right one. So
/// `ripple` means "this clip, and close the gap", whatever else is selected.
[[nodiscard]] Result<edit::CommandPtr> trimEdit(model::Project& project, model::SequenceId sequence,
                                                const std::vector<edit::ClipRef>& selection,
                                                const edit::ClipRef& dragged, edit::Edge edge,
                                                const time::RationalTime& delta, bool ripple);

}  // namespace zaro::ui
