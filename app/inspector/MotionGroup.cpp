#include "inspector/MotionGroup.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QPushButton>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"
#include "inspector/ParamRows.h"

namespace zaro::app::inspector {

MotionGroup::MotionGroup(QWidget* panel) : ClipGroup{panel}, panel_{panel} {
    positionX_ = makeSpin(-100000.0, 100000.0, 1.0, 1, " px");
    positionY_ = makeSpin(-100000.0, 100000.0, 1.0, 1, " px");
    scaleX_ = makeSpin(-100.0, 100.0, 0.01, 3);
    scaleY_ = makeSpin(-100.0, 100.0, 0.01, 3);
    rotation_ = makeSpin(-3600.0, 3600.0, 1.0, 2, QString::fromUtf8("°"));
    anchorX_ = makeSpin(-100000.0, 100000.0, 1.0, 1, " px");
    anchorY_ = makeSpin(-100000.0, 100000.0, 1.0, 1, " px");
    opacity_ = makeSpin(0.0, 1.0, 0.01, 3);
    // Percentages of the side each one cuts, which is what makes a crop mean
    // the same thing to a 4K master and to the proxy standing in for it. One
    // decimal: a tenth of a percent of a 4K frame is four pixels, which is
    // finer than anybody crops by hand and fine enough for an animated one.
    cropLeft_ = makeSpin(0.0, 100.0, 1.0, 1, " %");
    cropRight_ = makeSpin(0.0, 100.0, 1.0, 1, " %");
    cropTop_ = makeSpin(0.0, 100.0, 1.0, 1, " %");
    cropBottom_ = makeSpin(0.0, 100.0, 1.0, 1, " %");

    blend_ = new QComboBox(panel);
    blend_->setObjectName("blend-mode");
    for (const model::BlendMode mode : {model::BlendMode::Normal, model::BlendMode::Add,
                                        model::BlendMode::Multiply, model::BlendMode::Screen}) {
        blend_->addItem(QString::fromUtf8(model::toString(mode)), static_cast<int>(mode));
    }
}

void MotionGroup::build(ParamRows& rows) {
    QWidget* panel = panel_;
    auto* motion = new QGroupBox("Motion", panel);
    auto* form = new QFormLayout(motion);
    // The spans the sliders cover, where that is not the whole range the spin
    // box accepts. See `SliderSpan`: these ranges are what somebody drags
    // across, and the field beside each one still takes anything.
    //
    // Position and anchor reach a frame off either side of a 4K timeline, which
    // is as far as a clip can go and still be partly on screen. Scale stops at
    // 4x, and a flip is typed rather than dragged to -- there is no travel
    // between -1 and 1 worth spending half the control on. Rotation is one turn
    // each way; the spin box winds on past it for an animation that spins.
    constexpr SliderSpan kFrameSpan{-4000.0, 4000.0};
    constexpr SliderSpan kScaleSpan{0.0, 4.0};
    constexpr SliderSpan kTurnSpan{-360.0, 360.0};

    rows.add(form, "Position X", model::Param::PositionX, positionX_, kFrameSpan);
    rows.add(form, "Position Y", model::Param::PositionY, positionY_, kFrameSpan);
    rows.add(form, "Scale X", model::Param::ScaleX, scaleX_, kScaleSpan);
    rows.add(form, "Scale Y", model::Param::ScaleY, scaleY_, kScaleSpan);
    rows.add(form, "Rotation", model::Param::RotationDegrees, rotation_, kTurnSpan);
    rows.add(form, "Anchor X", model::Param::AnchorX, anchorX_, kFrameSpan);
    rows.add(form, "Anchor Y", model::Param::AnchorY, anchorY_, kFrameSpan);
    // Under the geometry that moves the picture and above the opacity that
    // fades it, because that is the order the three are reached in: crop the
    // shot to the part worth keeping, place it, then decide how solid it is.
    // Fitting several pictures into one frame is exactly that sequence, and it
    // is what these four rows are here for.
    rows.add(form, "Crop left", model::Param::CropLeft, cropLeft_);
    rows.add(form, "Crop right", model::Param::CropRight, cropRight_);
    rows.add(form, "Crop top", model::Param::CropTop, cropTop_);
    rows.add(form, "Crop bottom", model::Param::CropBottom, cropBottom_);
    rows.add(form, "Opacity", model::Param::Opacity, opacity_);
    // Blend has no stopwatch: it is a mode rather than a quantity, and there is
    // no meaningful value halfway between Multiply and Screen.
    form->addRow("Blend", blend_);

    // Pinning sits with Motion for the same reason stabilisation does: what it
    // changes is where the picture ends up.
    pin_ = new QPushButton("Pin to clip below", panel);
    pin_->setObjectName("pin-to-clip");
    pin_->setToolTip("Follow the position and scale of whatever is under this at the playhead");
    unpin_ = new QPushButton("Unpin", panel);
    unpin_->setObjectName("unpin");
    pinRow_ = new QWidget(panel);
    auto* pinRow = new QHBoxLayout(pinRow_);
    pinRow->setContentsMargins(0, 0, 0, 0);
    pinRow->addWidget(pin_);
    pinRow->addWidget(unpin_);
    form->addRow(pinRow_);
    connect(pin_, &QPushButton::clicked, this, [this] { emit pinRequested(); });
    connect(unpin_, &QPushButton::clicked, this, [this] { emit unpinRequested(); });

    // Stabilisation sits with Motion because that is what it changes, and next
    // to its own undo because an analysis somebody cannot throw away is one
    // they will not risk running.
    reframe_ = new QPushButton("Auto-reframe", panel);
    reframe_->setObjectName("auto-reframe");
    reframe_->setToolTip("Fill the sequence's frame with this shot, following what is in it");
    form->addRow(reframe_);
    connect(reframe_, &QPushButton::clicked, this, [this] { emit reframeRequested(); });
    // Remembered so `showMediaRows` can hide the whole run of media-only rows
    // together. Auto-reframe follows what is *in* a shot; there is nothing in a
    // rectangle to follow.
    form_ = form;

    stabilise_ = new QPushButton("Stabilise", panel);
    stabilise_->setObjectName("stabilise");
    stabilise_->setToolTip("Analyse this clip's own frames and hold the picture still");
    unstabilise_ = new QPushButton("Clear", panel);
    unstabilise_->setObjectName("stabilise-clear");
    unstabilise_->setToolTip("Throw the stabilisation away and put the framing back");
    stabiliseRow_ = new QWidget(panel);
    auto* stabiliseRow = new QHBoxLayout(stabiliseRow_);
    stabiliseRow->setContentsMargins(0, 0, 0, 0);
    stabiliseRow->addWidget(stabilise_);
    stabiliseRow->addWidget(unstabilise_);
    form->addRow(stabiliseRow_);
    connect(stabilise_, &QPushButton::clicked, this, [this] { emit stabiliseRequested(); });
    connect(unstabilise_, &QPushButton::clicked, this,
            [this] { emit clearStabilisationRequested(); });

    // Time remapping is a switch, not a stopwatch. Every other parameter has a
    // value the clip holds when nothing is animated; a remap that is not
    // animated is the clip's ordinary mapping, so there is nothing for a
    // stopwatch to turn off *to*.
    timeRemap_ = new QCheckBox("Time remap", panel);
    timeRemap_->setObjectName("time-remap");
    timeRemap_->setToolTip("Pick which frame shows when, with keyframes");
    freeze_ = new QPushButton("Freeze here", panel);
    freeze_->setObjectName("freeze-frame");
    freeze_->setToolTip("Hold the frame under the playhead for the whole clip");
    // Constant speed, above the varying kind. A clip plays at one rate or it
    // plays at a curve, and the two controls sit together because that is one
    // decision made two ways.
    speed_ = makeSpin(1.0, 10000.0, 5.0, 1, " %");
    speed_->setObjectName("clip-speed");
    speed_->setToolTip("How fast this clip plays. Whatever follows it on the track moves to suit");
    reverse_ = new QCheckBox("Reverse", panel);
    reverse_->setObjectName("clip-reverse");
    reverse_->setToolTip("Play the clip backwards");
    speedRow_ = new QWidget(panel);
    auto* speedRow = new QHBoxLayout(speedRow_);
    speedRow->setContentsMargins(0, 0, 0, 0);
    speedRow->addWidget(speed_, 1);
    speedRow->addWidget(reverse_);
    form->addRow("Speed", speedRow_);
    connect(speed_, &QDoubleSpinBox::valueChanged, this, [this] { pushSpeed(); });
    connect(reverse_, &QCheckBox::toggled, this, [this] { pushSpeed(); });

    remapRow_ = new QWidget(panel);
    auto* remapRow = new QHBoxLayout(remapRow_);
    remapRow->setContentsMargins(0, 0, 0, 0);
    remapRow->addWidget(timeRemap_);
    remapRow->addWidget(freeze_);
    form->addRow(remapRow_);
    connect(timeRemap_, &QCheckBox::toggled, this, [this](bool on) {
        if (!writable()) {
            return;
        }
        auto built = edit::makeSetTimeRemapped(*project_, {sequenceId_, track_}, clip_, on);
        if (!built) {
            return;
        }
        commands_->execute(*project_, std::move(*built));
        commands_->breakMerge();
        emit rereadWanted();
        emit edited();
    });
    connect(freeze_, &QPushButton::clicked, this, [this] {
        if (commands_ == nullptr || !clip_.isValid()) {
            return;
        }
        auto built = edit::makeFreezeFrame(*project_, {sequenceId_, track_}, clip_, position_);
        if (!built) {
            return;
        }
        commands_->execute(*project_, std::move(*built));
        commands_->breakMerge();
        emit rereadWanted();
        emit edited();
    });
    group_ = motion;
    motion->setObjectName("inspector-group-motion");

    connect(blend_, &QComboBox::currentIndexChanged, this, [this] {
        if (!writable()) {
            return;
        }
        pushBlend();
        commands_->breakMerge();
        emit edited();
    });
}

void MotionGroup::pushBlend() {
    if (!writable()) {
        return;
    }
    const auto mode = static_cast<model::BlendMode>(blend_->currentData().toInt());
    applyToSelection([this, mode](model::TrackId track, model::ClipId id) {
        return edit::makeSetBlendMode(*project_, {sequenceId_, track}, id, mode);
    });
}

void MotionGroup::showIdentity() {
    // Under this group's own guard as well as the panel's, so the blend list
    // moving back to Normal is not taken for somebody choosing it.
    filling_ = true;
    const model::Transform identity;
    positionX_->setValue(identity.positionX);
    positionY_->setValue(identity.positionY);
    scaleX_->setValue(identity.scaleX);
    scaleY_->setValue(identity.scaleY);
    rotation_->setValue(identity.rotationDegrees);
    anchorX_->setValue(identity.anchorX);
    anchorY_->setValue(identity.anchorY);
    cropLeft_->setValue(identity.cropLeft);
    cropRight_->setValue(identity.cropRight);
    cropTop_->setValue(identity.cropTop);
    cropBottom_->setValue(identity.cropBottom);
    opacity_->setValue(identity.opacity);
    blend_->setCurrentIndex(blend_->findData(static_cast<int>(model::BlendMode::Normal)));
    filling_ = false;
}

void MotionGroup::showMediaRows(bool visible) {
    for (QWidget* widget :
         {pinRow_, static_cast<QWidget*>(reframe_), stabiliseRow_, speedRow_, remapRow_}) {
        if (widget != nullptr) {
            form_->setRowVisible(widget, visible);
        }
    }
}

void MotionGroup::clearControls() {
    // The identity transform rather than whatever was last selected, and never
    // zeros in Scale or Opacity: those are meaningful values, and a disabled
    // panel displaying them reads as a clip that is scaled to nothing rather
    // than as no clip at all.
    const model::Transform identity;
    positionX_->setValue(identity.positionX);
    positionY_->setValue(identity.positionY);
    scaleX_->setValue(identity.scaleX);
    scaleY_->setValue(identity.scaleY);
    rotation_->setValue(identity.rotationDegrees);
    anchorX_->setValue(identity.anchorX);
    anchorY_->setValue(identity.anchorY);
    cropLeft_->setValue(identity.cropLeft);
    cropRight_->setValue(identity.cropRight);
    cropTop_->setValue(identity.cropTop);
    cropBottom_->setValue(identity.cropBottom);
    opacity_->setValue(identity.opacity);
    blend_->setCurrentIndex(blend_->findData(static_cast<int>(model::BlendMode::Normal)));
    timeRemap_->setChecked(false);
}

void MotionGroup::fillControls(const model::Clip& clip) {
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    const model::Track* track = sequence != nullptr ? sequence->findTrack(track_) : nullptr;
    const bool isVideo = track != nullptr && track->kind() == model::TrackKind::Video;

    // The values *at the playhead*, not the static ones: an animated parameter
    // has a different value at every frame, and showing the static one would
    // disagree with the picture on screen.
    const model::Transform transform = clip.transformAt(position_);
    positionX_->setValue(transform.positionX);
    positionY_->setValue(transform.positionY);
    scaleX_->setValue(transform.scaleX);
    scaleY_->setValue(transform.scaleY);
    rotation_->setValue(transform.rotationDegrees);
    anchorX_->setValue(transform.anchorX);
    anchorY_->setValue(transform.anchorY);
    cropLeft_->setValue(transform.cropLeft);
    cropRight_->setValue(transform.cropRight);
    cropTop_->setValue(transform.cropTop);
    cropBottom_->setValue(transform.cropBottom);
    opacity_->setValue(transform.opacity);
    blend_->setCurrentIndex(blend_->findData(static_cast<int>(clip.blend)));

    pin_->setEnabled(isVideo);
    unpin_->setEnabled(clip.pinnedTo.isValid());
    const bool stabilised = clip.animation.find(model::Param::StabiliseX) != nullptr;
    stabilise_->setEnabled(clip.graphic.kind == model::GraphicKind::None && !clip.nested.isValid());
    unstabilise_->setEnabled(stabilised);
    reframe_->setEnabled(isVideo);

    // Read rather than stored: a clip's speed is the ratio between its two
    // ranges, and asking the clip is the only way to be sure the number here
    // agrees with the picture. A remapped clip has no single speed, so the
    // control says so by standing down rather than by showing one of them.
    speed_->setValue(clip.speed() * 100.0);
    reverse_->setChecked(clip.reversed);
    // A still has no speed to change and nothing to play backwards: it is one
    // picture, and its length is set by trimming it. The controls stand down
    // rather than disappearing, so the panel does not change shape depending on
    // which clip is selected.
    const model::MediaRef* source =
        project_ != nullptr ? project_->findMedia(clip.source) : nullptr;
    const bool still = source != nullptr && source->info.isStill();
    speed_->setEnabled(!clip.isTimeRemapped() && !still);
    reverse_->setEnabled(!clip.isTimeRemapped() && !still);

    timeRemap_->setChecked(clip.isTimeRemapped());
    // Freezing a clip that is already frozen is a no-op the operation refuses,
    // so the button says so rather than letting somebody find out.
    freeze_->setEnabled(clip.timelineRange.contains(position_));
}

void MotionGroup::pushTransform() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr) {
        return;
    }
    // Per selected clip, and from what *that* clip already says: a parameter
    // that is animated keeps the static value it had, because the widget is
    // showing the animated one and baking it in would silently change what the
    // picture reverts to when animation is switched off. Which parameters those
    // are differs from clip to clip, so this cannot be worked out once.
    applyToSelection([this](model::TrackId track, model::ClipId id) -> Result<edit::CommandPtr> {
        const model::Clip* each = clipAt(track, id);
        if (each == nullptr) {
            return Error{ErrorCode::NotFound, "no such clip"};
        }
        model::Transform transform = each->transform;
        const auto isAnimated = [each](model::Param param) {
            const model::Curve* curve = each->animation.find(param);
            return curve != nullptr && !curve->empty();
        };
        if (!isAnimated(model::Param::PositionX)) {
            transform.positionX = positionX_->value();
        }
        if (!isAnimated(model::Param::PositionY)) {
            transform.positionY = positionY_->value();
        }
        if (!isAnimated(model::Param::ScaleX)) {
            transform.scaleX = scaleX_->value();
        }
        if (!isAnimated(model::Param::ScaleY)) {
            transform.scaleY = scaleY_->value();
        }
        if (!isAnimated(model::Param::RotationDegrees)) {
            transform.rotationDegrees = rotation_->value();
        }
        if (!isAnimated(model::Param::AnchorX)) {
            transform.anchorX = anchorX_->value();
        }
        if (!isAnimated(model::Param::AnchorY)) {
            transform.anchorY = anchorY_->value();
        }
        if (!isAnimated(model::Param::Opacity)) {
            transform.opacity = opacity_->value();
        }
        if (!isAnimated(model::Param::CropLeft)) {
            transform.cropLeft = cropLeft_->value();
        }
        if (!isAnimated(model::Param::CropRight)) {
            transform.cropRight = cropRight_->value();
        }
        if (!isAnimated(model::Param::CropTop)) {
            transform.cropTop = cropTop_->value();
        }
        if (!isAnimated(model::Param::CropBottom)) {
            transform.cropBottom = cropBottom_->value();
        }
        return edit::makeSetTransform(*project_, {sequenceId_, track}, id, transform);
    });
    emit edited();
}

void MotionGroup::pushSpeed() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr) {
        return;
    }
    auto built = edit::makeSetSpeed(*project_, {sequenceId_, track_}, clip_,
                                    speed_->value() / 100.0, reverse_->isChecked());
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    // Not re-read into the field. A speed has to land on a whole number of
    // frames, so 33% of a 40 frame clip is 121 frames and reads back as
    // 33.06% -- and writing that into the box a moment after somebody typed
    // 33 would look like the panel arguing with them. The clip is right; the
    // field says what was asked for until the selection changes.
    emit edited();
}

}  // namespace zaro::app::inspector
