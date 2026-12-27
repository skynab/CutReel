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

#include "inspector/ClipTarget.h"

class QWidget;

namespace zaro::app::inspector {

class ClipGroup : public ClipTarget {
    Q_OBJECT

public:
    /// The box the panel places in its column.
    [[nodiscard]] QWidget* group() const { return group_; }

    /// Nothing is selected: put the controls back to what a clip with none of
    /// this has, without writing any of it.
    void clear();
    /// Read `clip` into the controls, without writing any of it back.
    void fill(const model::Clip& clip);

protected:
    explicit ClipGroup(QObject* parent) : ClipTarget{parent} {}

    virtual void clearControls() {}
    virtual void fillControls(const model::Clip& clip) = 0;

    /// Whether a change in the controls should reach the model: there is a
    /// clip and somewhere to write it, and it is not `fill` or `clear` writing
    /// into the controls themselves.
    [[nodiscard]] bool writable() const {
        return !filling_ && commands_ != nullptr && clip_.isValid();
    }

    /// True while `fill` or `clear` is writing into the controls, so their
    /// change signals do not bounce straight back into the model.
    bool filling_{false};
    QWidget* group_{nullptr};
};

}  // namespace zaro::app::inspector
