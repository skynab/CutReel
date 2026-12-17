// A sound clip's level, balance and role, and the one decision that reads the
// role.
//
// Gain and pan are animatable rows (see ParamRows.h); this group owns the
// fields and writes their static values. The role is what the sound is *for*
// -- dialogue, music, effects -- and sits with "Duck under dialogue" because a
// role with nothing acting on it is a label somebody sets once and never sees
// again.
//
// The level and the role are values every selected clip can take, so both
// write to the whole selection. Ducking writes keyframes on the primary only:
// a curve is a piece of work on one clip, worked out from what is under it.
#pragma once

#include "inspector/ClipGroup.h"

class QComboBox;
class QDoubleSpinBox;
class QPushButton;

namespace zaro::render {
class AudioSource;
}

namespace zaro::app::inspector {

class ParamRows;

class AudioGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are, and gain and pan are added to `rows`.
    AudioGroup(QWidget* panel, ParamRows& rows);

    /// Where the dialogue is read from when ducking. Not owned.
    void setAudioSource(render::AudioSource* audio) { audio_ = audio; }

    /// Put `gainDb` and `pan` in the fields, without writing them. The panel
    /// holds its own filling flag around this, which is what keeps the rows
    /// from writing them.
    void setLevel(double gainDb, double pan);
    /// Write the level the fields show to every selected clip. A parameter
    /// that animates on a clip keeps its curve and its static value there.
    void pushLevel();

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    void pushRole();
    /// Write the automation somebody would otherwise have drawn.
    ///
    /// Reported through the panel rather than a dialog: the answer is visible
    /// on the timeline the moment it lands, and a clip with no speech over it
    /// is not an error -- it is a clip nothing was in the way of.
    void duckUnderDialogue();

    QDoubleSpinBox* gain_{nullptr};
    QDoubleSpinBox* pan_{nullptr};
    QComboBox* role_{nullptr};
    QPushButton* duck_{nullptr};
    render::AudioSource* audio_{nullptr};
};

}  // namespace zaro::app::inspector
