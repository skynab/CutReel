// The animatable rows of the inspector: one per parameter that can change over
// time, whichever group it sits in.
//
// Position, scale, rotation and crop in Motion; temperature through saturation
// in Colour; a title's reveal; a clip's gain and pan. Each is the same row -- a
// stopwatch, a keyframe diamond, a slider and a value field -- and behaves the
// same way: a typed value is a keyframe at the playhead once the parameter
// animates, and the static value until then. Owned here rather than by the
// groups the rows sit in, because three things about them are panel-wide: every
// value field is one width so the column lines up, the keyframe buttons are
// refreshed together whenever the playhead moves, and a multi-selection marks
// whichever rows its clips disagree about.
//
// **The static value is the group's to write.** A parameter that does not
// animate is part of a transform, a correction or a level, and each of those is
// written whole by the group that owns it. So a row hands that write back to the
// panel by parameter, and keeps the keyframes for itself.
#pragma once

#include <QString>
#include <functional>
#include <optional>
#include <vector>

#include "zaro/core/model/Animation.h"

#include "inspector/ClipTarget.h"

class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QSlider;
class QToolButton;
class QWidget;

namespace zaro::app::inspector {

/// What a row's slider spans, when that is not what its spin box allows.
///
/// Most parameters have one range and it is both: opacity is 0 to 1 wherever
/// you ask. The exceptions are the ones whose spin box range is a guard rail
/// rather than a working range -- position is clamped at ±100000px so that a
/// number nobody meant cannot corrupt a transform, and a slider across two
/// hundred thousand pixels moves by six hundred of them per pixel of travel,
/// which is not a control. So the slider covers what people actually work in
/// and the spin box still takes the rest.
///
/// The cost is that a value outside the span pins the knob to the end while
/// the number beside it says something else. That is the honest display of
/// "further than this control goes", and it is why the number is next to it.
struct SliderSpan {
    double lo{0.0};
    double hi{1.0};
};

class ParamRows : public ClipTarget {
public:
    /// `panelFilling` says whether the panel is writing the model's values into
    /// its own controls, when nothing a row does should reach the model.
    /// `writeStatic` writes a parameter's static value, for one that does not
    /// animate -- see the file comment.
    ParamRows(QWidget* panel, std::function<bool()> panelFilling,
              std::function<void(model::Param)> writeStatic);

    /// Add a row for `param` to `form`, around `spin`, which the caller made
    /// and keeps. The controls are made as children of the panel, the way the
    /// rest of the panel's are.
    void add(QFormLayout* form, const QString& label, model::Param param, QDoubleSpinBox* spin,
             std::optional<SliderSpan> span = {});

    /// The widest any row's value field asks to be.
    [[nodiscard]] int widestField() const;
    /// Once every row exists: give every value field `width`, so the sliders
    /// all end in the same place, and start sending typed values to the model.
    void finish(int width);

    /// Put every row's knob where its value is.
    ///
    /// Explicit rather than left to the spin box's `valueChanged`, because that
    /// does not fire when a value is written that the box already held --
    /// which is most of them, most of the time. Relying on it leaves every
    /// parameter still at its default showing a knob parked at the left end,
    /// saying something the number beside it flatly contradicts.
    void syncSliders();
    /// Show which rows animate and which have a keyframe at the playhead.
    void syncKeyframeButtons();
    /// Put a `*` on the rows the selection does not agree about, and take it
    /// off again when it does. `primaryName` is the clip whose values the
    /// fields are showing.
    void markDisagreements(const QString& primaryName);
    /// Hide or show one parameter's row, spacing and all.
    void setRowVisible(model::Param param, bool visible);

private:
    /// One animatable parameter: its slider and spin box, its stopwatch, and
    /// the button that adds or removes a keyframe at the playhead.
    struct Row {
        model::Param param{};
        /// The form this row was added to, and the widget holding its
        /// controls. Kept so a row can be hidden on its own: an adjustment
        /// layer has an opacity and a blend mode but no position, and greying
        /// out four fields it can never use says less than not drawing them.
        ///
        /// Hidden through `QFormLayout::setRowVisible` rather than by hiding
        /// the two widgets, because a form leaves the row's spacing behind when
        /// its contents are merely invisible -- which reads as a gap somebody
        /// forgot to fill.
        QFormLayout* form{nullptr};
        QWidget* line{nullptr};
        /// This row's name, so it can be marked when the clips in a
        /// multi-selection do not agree about the value.
        QLabel* label{nullptr};
        QSlider* slider{nullptr};
        QDoubleSpinBox* spin{nullptr};
        QToolButton* stopwatch{nullptr};
        QToolButton* keyframe{nullptr};
        /// What this row's slider spans, which is not always what its spin box
        /// allows. See `SliderSpan`.
        double sliderLo{0.0};
        double sliderHi{1.0};
    };

    /// Whether every selected clip agrees about a parameter's value at the
    /// playhead. A row whose clips disagree is marked rather than silently
    /// showing one of them.
    [[nodiscard]] bool agreesOn(model::Param param) const;
    void push(model::Param param, double value);
    void toggleAnimated(model::Param param, bool on);
    void toggleKeyframe(model::Param param);

    QWidget* panel_{nullptr};
    std::function<bool()> panelFilling_;
    std::function<void(model::Param)> writeStatic_;
    std::vector<Row> rows_;
    /// True while a row's slider and its spin box are copying a value to each
    /// other, so the second one does not send it back.
    ///
    /// Distinct from the panel's filling, which stops a value reaching the
    /// model at all. This one has to let it through: dragging a slider *is* an
    /// edit, and it reaches the model by way of the spin box, which is the one
    /// place that rounds and clamps a value the way the panel displays it.
    bool syncing_{false};
};

}  // namespace zaro::app::inspector
