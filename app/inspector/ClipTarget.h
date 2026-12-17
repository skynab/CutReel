// Something in the inspector that reads and writes the selected clips.
//
// The half of a clip group that is not a box of controls: which sequence the
// panel is bound to, which clips are selected, where the playhead is, and the
// three things it can tell the panel back. Its own class because two kinds of
// thing need it -- a group (ClipGroup.h), and the animatable rows every group
// shares (ParamRows.h), which belong to no one group's box.
//
// The panel tells every target about a change of binding, selection or
// playhead in one loop, so none of them can be left looking at a clip the
// others have moved on from.
#pragma once

#include <QObject>
#include <optional>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Ids.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/ui/SequenceBinding.h"

#include "inspector/ClipEdits.h"

namespace zaro::model {
struct Clip;
}

namespace zaro::app::inspector {

class ClipTarget : public QObject {
    Q_OBJECT

public:
    void bind(const ui::SequenceBinding& binding);
    /// Which clip the controls are about -- an invalid clip for none -- and the
    /// rest of the selection, which a target writes to only through
    /// `applyToSelection`.
    void select(model::TrackId track, model::ClipId clip, std::vector<edit::ClipRef> others) {
        track_ = track;
        clip_ = clip;
        others_ = std::move(others);
    }
    /// Where the playhead is, for controls whose value depends on it.
    void setPosition(const time::RationalTime& position) { position_ = position; }

signals:
    /// Something was written to the selected clip.
    void edited();
    /// What was written changes more than this target shows -- a key's kind
    /// decides which of its own rows are live, a cut moves the clip -- so the
    /// panel reads the whole clip again. Sent before `edited`, which is the
    /// order the panel always did the two in.
    void rereadWanted();
    /// Keyframes were added, removed or moved. See
    /// `EffectControls::keyframesChanged`.
    void keyframesChanged();

protected:
    explicit ClipTarget(QObject* parent) : QObject{parent} {}

    /// The selected clip, or null when there is none or it has gone.
    [[nodiscard]] const model::Clip* selectedClip() const;
    /// Any clip in the bound sequence, by track and id. A writer for a
    /// multi-selection needs it, because each clip's edit reads that clip's own
    /// state rather than the primary's.
    [[nodiscard]] const model::Clip* clipAt(model::TrackId track, model::ClipId clip) const;
    /// The playhead in the selected clip's source time. See
    /// `inspector::keyframeTime`.
    [[nodiscard]] std::optional<time::RationalTime> keyframeTime() const;
    /// Run an edit against every selected clip, as one undo step. See
    /// `inspector::applyToEach`.
    void applyToSelection(const ClipEditBuilder& build);

    model::Project* project_{nullptr};
    model::SequenceId sequenceId_;
    edit::CommandStack* commands_{nullptr};
    model::TrackId track_;
    model::ClipId clip_;
    /// The rest of the selection. The primary is `track_` and `clip_` and is
    /// not repeated here.
    std::vector<edit::ClipRef> others_;
    time::RationalTime position_;
};

}  // namespace zaro::app::inspector
