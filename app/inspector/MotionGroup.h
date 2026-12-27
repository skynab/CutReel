// Motion: where the picture sits in the frame, how solid it is, and how fast
// the clip plays.
//
// Position, scale, rotation, anchor, crop and opacity are animatable rows (see
// ParamRows.h); this group owns their fields and writes their static values,
// as one transform per selected clip. Under them, the controls that move the
// picture without being a number -- pinning, auto-reframe, stabilisation -- and
// the clip's timing: a constant speed, a remap curve, a freeze.
//
// **Built in two steps, deliberately.** The fields and the blend list are made
// when this is constructed, which the panel does where it used to make them:
// before the Motion box and before the colour fields. The box and the rest are
// made by `build`, where the panel used to build Motion. Qt orders tabbing by
// when a widget joins the window, so making the blend list later would have
// moved it in the tab order -- a change worth making, but on purpose and on its
// own rather than as a side effect of moving code.
#pragma once

#include "inspector/ClipGroup.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QPushButton;

namespace zaro::app::inspector {

class ParamRows;

class MotionGroup : public ClipGroup {
    Q_OBJECT

public:
    /// Makes the value fields and the blend list -- the blend list as a child
    /// of `panel`. See the file comment.
    explicit MotionGroup(QWidget* panel);
    /// Make the box and everything else in it, adding the rows to `rows`.
    void build(ParamRows& rows);

    /// Put the identity transform and a normal blend in the controls, without
    /// writing anything. The panel's reset arrow writes both after.
    void showIdentity();
    /// Write the transform the fields show to every selected clip. A parameter
    /// that animates on a clip keeps the static value it had there.
    void pushTransform();
    /// Write the blend mode the list shows to every selected clip. Emits
    /// nothing and leaves the merge alone: the list's own handler does both,
    /// and the reset arrow folds this into the same step as the transform.
    void pushBlend();
    /// Show or hide the rows that need a file behind the clip: pinning,
    /// auto-reframe, stabilisation and retiming.
    void showMediaRows(bool visible);

signals:
    /// Pin this clip to whatever is under it, or let it go. See
    /// `EffectControls::pinRequested`.
    void pinRequested();
    void unpinRequested();
    /// Recompose this clip for the sequence's shape.
    void reframeRequested();
    /// Hold this clip still, or throw the analysis away.
    void stabiliseRequested();
    void clearStabilisationRequested();

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    /// How fast the clip plays, and which way. Written through
    /// `edit::makeSetSpeed`, which restretches the timeline range and ripples
    /// what follows.
    void pushSpeed();

    QWidget* panel_{nullptr};
    QDoubleSpinBox* positionX_{nullptr};
    QDoubleSpinBox* positionY_{nullptr};
    QDoubleSpinBox* scaleX_{nullptr};
    QDoubleSpinBox* scaleY_{nullptr};
    QDoubleSpinBox* rotation_{nullptr};
    QDoubleSpinBox* anchorX_{nullptr};
    QDoubleSpinBox* anchorY_{nullptr};
    /// How much of each edge of the source is cut away, as a percentage of
    /// that side. Four fields rather than a rectangle, because that is how
    /// somebody works: one edge at a time, against what is on screen.
    QDoubleSpinBox* cropLeft_{nullptr};
    QDoubleSpinBox* cropRight_{nullptr};
    QDoubleSpinBox* cropTop_{nullptr};
    QDoubleSpinBox* cropBottom_{nullptr};
    QDoubleSpinBox* opacity_{nullptr};
    QComboBox* blend_{nullptr};

    /// The form, and the rows in it that only mean something for a clip with a
    /// file behind it. Held as widgets rather than layouts so they can be
    /// hidden for a clip that generates what it shows.
    QFormLayout* form_{nullptr};
    QWidget* pinRow_{nullptr};
    QPushButton* pin_{nullptr};
    QPushButton* unpin_{nullptr};
    QPushButton* reframe_{nullptr};
    QWidget* stabiliseRow_{nullptr};
    QPushButton* stabilise_{nullptr};
    QPushButton* unstabilise_{nullptr};
    /// How fast the clip plays, as a percentage, and which way.
    ///
    /// Not stored on the clip -- speed is the ratio between its two ranges --
    /// which is why it is not a row: it has no keyframes, and it changes how
    /// long the clip is rather than what it looks like.
    QWidget* speedRow_{nullptr};
    QDoubleSpinBox* speed_{nullptr};
    QCheckBox* reverse_{nullptr};
    /// Time remapping: a switch rather than a stopwatch, because a remap that
    /// is not keyframed is not a remap -- see model::Param::TimeRemap.
    QWidget* remapRow_{nullptr};
    QCheckBox* timeRemap_{nullptr};
    QPushButton* freeze_{nullptr};
};

}  // namespace zaro::app::inspector
