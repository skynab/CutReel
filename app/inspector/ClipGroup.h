// A group of the Inspector page that is about one clip.
//
// The keyer, the mask, the effect stack, the repair: each is a box of controls
// that reads one part of the selected clip and writes it back. Most are shown
// for a single clip only -- a key or a mask is a piece of work on one clip, and
// there is no sense in which five clips share one -- and write to the primary.
// The few that are values every selected clip can take, the repair among them,
// write through `applyToSelection`, which reaches all of them as one undo step.
//
// **The panel still decides when a group is shown.** Which groups a kind of clip
// has, which tab is up, and whether editing is enabled are questions about the
// whole selection, so EffectControls answers them and asks each group for its
// box. A group fills, clears and writes; nothing else.
#pragma once

#include <QObject>
#include <optional>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Ids.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/ui/SequenceBinding.h"

#include "inspector/ClipEdits.h"

class QWidget;

namespace zaro::model {
struct Clip;
}

namespace zaro::app::inspector {

class ClipGroup : public QObject {
    Q_OBJECT

public:
    void bind(const ui::SequenceBinding& binding);
    /// Which clip the controls are about -- an invalid clip for none -- and the
    /// rest of the selection, which a group writes to only through
    /// `applyToSelection`.
    void select(model::TrackId track, model::ClipId clip, std::vector<edit::ClipRef> others) {
        track_ = track;
        clip_ = clip;
        others_ = std::move(others);
    }
    /// Where the playhead is, for a group whose controls depend on it.
    void setPosition(const time::RationalTime& position) { position_ = position; }

    /// The box the panel places in its column.
    [[nodiscard]] QWidget* group() const { return group_; }

    /// Nothing is selected: put the controls back to what a clip with none of
    /// this has, without writing any of it.
    void clear();
    /// Read `clip` into the controls, without writing any of it back.
    void fill(const model::Clip& clip);

signals:
    /// Something was written to the selected clip.
    void edited();
    /// What was written changes more than this group shows -- a key's kind
    /// decides which of its own rows are live, a cut moves the clip -- so the
    /// panel reads the whole clip again. Sent before `edited`, which is the
    /// order the panel always did the two in.
    void rereadWanted();
    /// Keyframes were added, removed or moved. See
    /// `EffectControls::keyframesChanged`.
    void keyframesChanged();

protected:
    explicit ClipGroup(QObject* parent) : QObject{parent} {}

    virtual void clearControls() {}
    virtual void fillControls(const model::Clip& clip) = 0;

    /// The selected clip, or null when there is none or it has gone.
    [[nodiscard]] const model::Clip* selectedClip() const;
    /// The playhead in the selected clip's source time. See
    /// `inspector::keyframeTime`.
    [[nodiscard]] std::optional<time::RationalTime> keyframeTime() const;
    /// Run an edit against every selected clip, as one undo step. See
    /// `inspector::applyToEach`.
    void applyToSelection(const ClipEditBuilder& build);
    /// Whether a change in the controls should reach the model: there is a
    /// clip and somewhere to write it, and it is not `fill` or `clear` writing
    /// into the controls themselves.
    [[nodiscard]] bool writable() const {
        return !filling_ && commands_ != nullptr && clip_.isValid();
    }

    model::Project* project_{nullptr};
    model::SequenceId sequenceId_;
    edit::CommandStack* commands_{nullptr};
    model::TrackId track_;
    model::ClipId clip_;
    /// The rest of the selection. The primary is `track_` and `clip_` and is
    /// not repeated here.
    std::vector<edit::ClipRef> others_;
    time::RationalTime position_;
    /// True while `fill` or `clear` is writing into the controls, so their
    /// change signals do not bounce straight back into the model.
    bool filling_{false};
    QWidget* group_{nullptr};
};

}  // namespace zaro::app::inspector
