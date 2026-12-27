#include "inspector/ParamRows.h"

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/ColorCorrection.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {
namespace {

/// What a value field needs around its text once the steppers are gone: the
/// frame, and enough air that a digit does not touch it.
constexpr int kFieldPad = 16;

/// What the stopwatch and keyframe diamonds carry around their glyph. Between
/// them and the panel's field height (`kFieldHeight` in EffectControls.cpp),
/// these are the tallest thing in a row, so they are what a row's height
/// actually is -- the label, the slider and the gap all fit inside.
constexpr int kDiamondPad = 4;

/// How many steps a parameter slider has between its ends.
///
/// Finer than the panel is wide at any size it docks at, so a drag never
/// quantises visibly, and coarse enough that an arrow key moves the value by
/// something a person can see.
constexpr int kSliderSteps = 1000;

/// Where on a slider spanning [lo, hi] the value `value` sits.
///
/// Pinned to an end rather than left where it was when the value is outside the
/// span: a knob that stayed put while the number moved would be describing a
/// different value.
int stepFor(double value, double lo, double hi) {
    const double where = hi > lo ? (value - lo) / (hi - lo) : 0.0;
    return static_cast<int>(std::lround(std::clamp(where, 0.0, 1.0) * kSliderSteps));
}

/// A slider that does not move when the panel is scrolled past it.
///
/// The same hazard `makeSpin` guards against, and the more dangerous half of
/// it: a spin box under the pointer at least shows what it changed, while a
/// slider nudged during a scroll looks like nothing happened until the picture
/// is wrong. Qt gives a slider wheel focus by default, so this says otherwise.
class ParamSlider : public QSlider {
public:
    explicit ParamSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent) {
        setFocusPolicy(Qt::StrongFocus);
    }

protected:
    void wheelEvent(QWheelEvent* event) override {
        if (!hasFocus()) {
            event->ignore();
            return;
        }
        QSlider::wheelEvent(event);
    }
};

/// What a clip says a parameter is at a moment, for the rows the panel shows.
///
/// The panel has no generic reader -- each group asks the clip its own way,
/// `transformAt` and `colorAt` and `gainDbAt` -- and comparing two clips row by
/// row needs one. Anything not on a row answers with its own value from the
/// primary group it belongs to; the parameters with no row here never reach it.
[[nodiscard]] double parameterAt(const model::Clip& clip, model::Param param,
                                 const time::RationalTime& at) {
    switch (param) {
        case model::Param::GainDb:
            return clip.gainDbAt(at);
        case model::Param::Pan:
            return clip.panAt(at);
        case model::Param::Temperature:
        case model::Param::Tint:
        case model::Param::Exposure:
        case model::Param::Contrast:
        case model::Param::Saturation: {
            const model::ColorCorrection colour = clip.colorAt(at);
            switch (param) {
                case model::Param::Temperature:
                    return colour.temperature;
                case model::Param::Tint:
                    return colour.tint;
                case model::Param::Exposure:
                    return colour.exposure;
                case model::Param::Contrast:
                    return colour.contrast;
                default:
                    return colour.saturation;
            }
        }
        case model::Param::TextReveal:
            // Not on the transform and not on the colour: the only parameter
            // whose value lives nowhere but its own curve, and whose value
            // without one is all of the text.
            return clip.parameterAt(model::Param::TextReveal, at);
        default:
            break;
    }
    const model::Transform transform = clip.transformAt(at);
    switch (param) {
        case model::Param::PositionX:
            return transform.positionX;
        case model::Param::PositionY:
            return transform.positionY;
        case model::Param::ScaleX:
            return transform.scaleX;
        case model::Param::ScaleY:
            return transform.scaleY;
        case model::Param::RotationDegrees:
            return transform.rotationDegrees;
        case model::Param::AnchorX:
            return transform.anchorX;
        case model::Param::AnchorY:
            return transform.anchorY;
        case model::Param::Opacity:
            return transform.opacity;
        case model::Param::CropLeft:
            return transform.cropLeft;
        case model::Param::CropRight:
            return transform.cropRight;
        case model::Param::CropTop:
            return transform.cropTop;
        case model::Param::CropBottom:
            return transform.cropBottom;
        default:
            return 0.0;
    }
}

}  // namespace

ParamRows::ParamRows(QWidget* panel, std::function<bool()> panelFilling,
                     std::function<void(model::Param)> writeStatic)
    : ClipTarget{panel},
      panel_{panel},
      panelFilling_{std::move(panelFilling)},
      writeStatic_{std::move(writeStatic)} {}

void ParamRows::add(QFormLayout* form, const QString& label, model::Param param,
                    QDoubleSpinBox* spin, std::optional<SliderSpan> span) {
    // A diamond for the stopwatch and a diamond for the keyframe: the same
    // symbol every editor uses, and the difference between them is that one
    // says "this parameter animates" and the other says "it has a value here".
    auto* stopwatch = new QToolButton(panel_);
    stopwatch->setText(QString::fromUtf8("⏱"));
    stopwatch->setCheckable(true);
    stopwatch->setToolTip("Animate this parameter");
    stopwatch->setAutoRaise(true);
    // Named so the widget can be found by what it controls rather than by its
    // position in the layout, which is what a self-test driving the real panel
    // needs and what stylesheets want anyway.
    stopwatch->setObjectName(QString{"stopwatch:"} + model::toString(param));

    auto* keyframe = new QToolButton(panel_);
    keyframe->setText(QString::fromUtf8("◆"));
    keyframe->setCheckable(true);
    keyframe->setToolTip("Keyframe at the playhead");
    keyframe->setAutoRaise(true);
    keyframe->setObjectName(QString{"keyframe:"} + model::toString(param));

    // Square and compact, so two buttons per row do not push the value out of
    // the panel -- and so that they do not set how tall the row is.
    //
    // They did. With the forms tightened to the panel's row gap, these two were
    // the only thing left holding a row open: the label, the slider and the
    // field all sit inside the height a bordered button asks for, so every
    // pixel of padding here was a pixel on every row of the panel. Four rather
    // than eight leaves a target still comfortably clickable and gives back
    // most of a group's worth of screen down a long column.
    const int side = stopwatch->fontMetrics().height() + kDiamondPad;
    for (QToolButton* button : {stopwatch, keyframe}) {
        button->setFixedSize(side, side);
    }

    // The span the slider covers. The spin box's own range unless the caller
    // said otherwise, which it does for the parameters whose range is a guard
    // rail rather than something anybody drags across. See `SliderSpan`.
    const double lo = span ? span->lo : spin->minimum();
    const double hi = span ? span->hi : spin->maximum();

    auto* slider = new ParamSlider(panel_);
    slider->setRange(0, kSliderSteps);
    // Named for what it controls, as the two buttons above are, so a self-test
    // driving the real panel can find a row by its parameter rather than by
    // where it happens to sit in the layout.
    slider->setObjectName(QString{"slider:"} + model::toString(param));
    spin->setObjectName(QString{"spin:"} + model::toString(param));
    slider->setToolTip(label);
    // Enough travel to be worth dragging, and no more: the value beside it is
    // what the row is for, and a slider that pushed the number out of the panel
    // would have taken the readable half away to add the coarse one.
    slider->setMinimumWidth(56);

    // No steppers on a row that has a slider. They were how a value was nudged
    // without typing it, and that is what the slider and the arrow keys are for
    // now -- so they are twenty pixels of the panel spent twice on one job, and
    // the design draws a plain field.
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    // Narrowed to the values the row will actually show. Position is clamped at
    // ±100000px so a typo cannot corrupt a transform, and a field sized for
    // "-100000.0 px" is three quarters of the panel spent on a number nobody
    // will see.
    spin->setMinimumWidth(widthForRange(spin, lo, hi, spin->decimals(), spin->suffix(), kFieldPad));

    auto* line = new QWidget(panel_);
    auto* row = new QHBoxLayout(line);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    row->addWidget(stopwatch);
    row->addWidget(keyframe);
    row->addWidget(slider, 1);
    row->addWidget(spin);

    // The label keeps the width it needs. A form column is free to shrink to
    // whatever is left over, and "Position X" reading as "Position" next to
    // another row reading "Position" is worse than a narrow value field --
    // twice now a control has shipped with its name cut in half.
    auto* text = new QLabel(label, panel_);
    // Kept, because `markDisagreements` appends to it and has to be able to
    // take that back without having to know how to spell the name again.
    text->setProperty("rowLabel", label);
    // Room for the mark as well as the name, so putting one on does not move
    // the value column.
    text->setMinimumWidth(text->fontMetrics().horizontalAdvance(label + " *"));
    form->addRow(text, line);

    connect(stopwatch, &QToolButton::clicked, this,
            [this, param](bool on) { toggleAnimated(param, on); });
    connect(keyframe, &QToolButton::clicked, this, [this, param] { toggleKeyframe(param); });

    // The two halves of the row keep each other in step, and the spin box is
    // the half that talks to the model. A slider drag therefore takes the same
    // path a typed value does -- rounded and clamped the way the panel displays
    // it, pushed with the same merge key, so the whole drag is one undo step.
    connect(slider, &QSlider::valueChanged, this, [this, spin, lo, hi](int step) {
        if (syncing_) {
            return;
        }
        syncing_ = true;
        spin->setValue(lo + (hi - lo) * step / kSliderSteps);
        syncing_ = false;
    });
    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, slider, lo, hi](double value) {
        if (syncing_) {
            return;
        }
        syncing_ = true;
        slider->setValue(stepFor(value, lo, hi));
        syncing_ = false;
    });

    rows_.push_back(Row{param, form, line, text, slider, spin, stopwatch, keyframe, lo, hi});
}

int ParamRows::widestField() const {
    int widest = 0;
    for (const Row& row : rows_) {
        widest = std::max(widest, row.spin->minimumWidth());
    }
    return widest;
}

void ParamRows::finish(int width) {
    for (const Row& row : rows_) {
        row.spin->setFixedWidth(width);

        const model::Param param = row.param;
        connect(row.spin, &QDoubleSpinBox::valueChanged, this,
                [this, param](double value) { push(param, value); });
    }
}

void ParamRows::syncSliders() {
    for (const Row& row : rows_) {
        // Blocked rather than guarded by `syncing_`: this runs while the panel
        // is filling, and a slider that answered here would write the model's
        // own value back at it as though somebody had dragged it.
        QSignalBlocker block{row.slider};
        row.slider->setValue(stepFor(row.spin->value(), row.sliderLo, row.sliderHi));
    }
}

void ParamRows::syncKeyframeButtons() {
    const model::Clip* clip = selectedClip();
    const auto when = keyframeTime();
    for (const Row& row : rows_) {
        const model::Curve* curve = clip != nullptr ? clip->animation.find(row.param) : nullptr;
        const bool animated = curve != nullptr && !curve->empty();
        QSignalBlocker blockStopwatch{row.stopwatch};
        QSignalBlocker blockKeyframe{row.keyframe};
        row.stopwatch->setChecked(animated);
        // Only meaningful once the parameter animates, and only where the
        // playhead is actually over the clip.
        row.keyframe->setEnabled(animated && when.has_value());
        row.keyframe->setChecked(animated && when.has_value() && curve->at(*when) != nullptr);
        row.stopwatch->setEnabled(when.has_value());
    }
}

bool ParamRows::agreesOn(model::Param param) const {
    if (others_.empty() || project_ == nullptr) {
        return true;
    }
    const model::Clip* primary = selectedClip();
    if (primary == nullptr) {
        return true;
    }
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    if (sequence == nullptr) {
        return true;
    }
    const double wanted = parameterAt(*primary, param, position_);
    for (const edit::ClipRef& other : others_) {
        const model::Track* track = sequence->findTrack(other.track);
        const model::Clip* clip = track == nullptr ? nullptr : track->find(other.clip);
        if (clip == nullptr) {
            continue;
        }
        // Compared at the playhead, like everything else the panel shows: two
        // clips with the same static opacity and different fades on them do not
        // agree about opacity *here*, which is the value in the box.
        if (std::fabs(parameterAt(*clip, param, position_) - wanted) > 1e-9) {
            return false;
        }
    }
    return true;
}

void ParamRows::markDisagreements(const QString& primaryName) {
    for (const Row& row : rows_) {
        if (row.label == nullptr) {
            continue;
        }
        const bool agrees = agreesOn(row.param);
        // An asterisk rather than an emptied field: a blank box invites
        // somebody to think the value is zero, and the number that is there is
        // at least true of the clip the header names.
        const QString base = row.label->property("rowLabel").toString();
        row.label->setText(agrees ? base : base + " *");
        row.label->setToolTip(agrees ? QString{}
                                     : QString{"The selected clips do not agree about this. "
                                               "The value shown is %1's; changing it sets all of "
                                               "them."}
                                           .arg(primaryName));
    }
}

void ParamRows::setRowVisible(model::Param param, bool visible) {
    for (const Row& row : rows_) {
        if (row.param == param && row.form != nullptr && row.line != nullptr) {
            row.form->setRowVisible(row.line, visible);
        }
    }
}

void ParamRows::toggleAnimated(model::Param param, bool on) {
    const auto when = keyframeTime();
    if (panelFilling_() || commands_ == nullptr || !clip_.isValid() || !when.has_value()) {
        emit rereadWanted();  // put the button back where the model says it is
        return;
    }
    auto built = edit::makeSetParameterAnimated(*project_, {sequenceId_, track_}, clip_, param, on,
                                                position_);
    if (!built) {
        emit rereadWanted();
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit rereadWanted();
    emit keyframesChanged();
    emit edited();
}

void ParamRows::toggleKeyframe(model::Param param) {
    const auto when = keyframeTime();
    if (panelFilling_() || commands_ == nullptr || !clip_.isValid() || !when.has_value()) {
        emit rereadWanted();
        return;
    }
    const model::Clip* clip = selectedClip();
    const model::Curve* curve = clip != nullptr ? clip->animation.find(param) : nullptr;
    const bool exists = curve != nullptr && curve->at(*when) != nullptr;

    auto built =
        exists ? edit::makeRemoveKeyframe(*project_, {sequenceId_, track_}, clip_, param, *when)
               : edit::makeSetKeyframe(*project_, {sequenceId_, track_}, clip_, param, *when,
                                       clip->parameterAt(param, position_));
    if (!built) {
        emit rereadWanted();
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit rereadWanted();
    emit keyframesChanged();
    emit edited();
}

void ParamRows::push(model::Param param, double value) {
    if (panelFilling_() || commands_ == nullptr || !clip_.isValid()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr) {
        return;
    }
    const model::Curve* curve = clip->animation.find(param);
    if (curve == nullptr || curve->empty()) {
        // Not animated: the static value, which belongs to the group the row
        // sits in. See the file comment.
        writeStatic_(param);
        return;
    }

    // Animated, so a value typed at the playhead is a keyframe there. Editing
    // the static value instead would appear to do nothing, since the curve wins
    // everywhere.
    const auto when = keyframeTime();
    if (!when.has_value()) {
        return;  // the playhead is not over this clip; there is nowhere to put it
    }
    auto built =
        edit::makeSetKeyframe(*project_, {sequenceId_, track_}, clip_, param, *when, value);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    syncKeyframeButtons();
    emit keyframesChanged();
    emit edited();
}

}  // namespace zaro::app::inspector
