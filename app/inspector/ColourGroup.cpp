#include "inspector/ColourGroup.h"

#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <fstream>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/ColorCorrection.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/render/BakeLut.h"

#include "CurveEditor.h"
#include "Say.h"
#include "inspector/Fields.h"
#include "inspector/ParamRows.h"

namespace zaro::app::inspector {

ColourGroup::ColourGroup(QWidget* panel, ParamRows& rows) : ClipGroup{panel}, panel_{panel} {
    // The units a panel shows, not the ones the arithmetic wants: stops for
    // exposure, -100..100 for the rest, 100 for neutral saturation.
    temperature_ = makeSpin(-100.0, 100.0, 1.0, 1);
    tint_ = makeSpin(-100.0, 100.0, 1.0, 1);
    // "EV" rather than "stops": the same unit, and it fits in the field. A
    // suffix that gets cut off reads as a different number, not as a shorter
    // label.
    exposure_ = makeSpin(-6.0, 6.0, 0.1, 2, " EV");
    contrast_ = makeSpin(-100.0, 100.0, 1.0, 1);
    saturation_ = makeSpin(0.0, 200.0, 1.0, 1);

    auto* colour = new QGroupBox("Colour", panel);
    group_ = colour;
    colour->setObjectName("inspector-group-colour");
    auto* form = new QFormLayout(colour);
    form_ = form;
    rows.add(form, "Temperature", model::Param::Temperature, temperature_);
    rows.add(form, "Tint", model::Param::Tint, tint_);
    rows.add(form, "Exposure", model::Param::Exposure, exposure_);
    rows.add(form, "Contrast", model::Param::Contrast, contrast_);
    rows.add(form, "Saturation", model::Param::Saturation, saturation_);
    curves_ = new CurveEditor(panel);
    form->addRow(curves_);
    connect(curves_, &CurveEditor::curvesChanged, this,
            [this](const model::ToneCurves& changed, bool committed) {
                pushCurves(changed, committed);
            });
    connect(curves_, &CurveEditor::colorCurvesChanged, this,
            [this](const model::ColorCurves& changed, bool committed) {
                pushColorCurves(changed, committed);
            });

    // A look LUT. Shown inside the colour group, between the primary and the
    // curves, which is where it is applied.
    lutName_ = new QLabel("No LUT", panel);
    lutName_->setObjectName("lut-name");
    lutLoad_ = new QPushButton("Load LUT...", panel);
    lutClear_ = new QPushButton("Clear", panel);
    lutSave_ = new QPushButton("Save look…", panel);
    lutSave_->setObjectName("save-look");
    lutSave_->setToolTip("Write this clip's grade out as a .cube");
    lutAmount_ = makeSpin(0.0, 1.0, 0.05, 3);
    lutAmount_->setObjectName("lut-amount");

    auto* lutRow = new QWidget(panel);
    auto* lutLayout = new QHBoxLayout(lutRow);
    lutLayout->setContentsMargins(0, 0, 0, 0);
    lutLayout->addWidget(lutLoad_);
    lutLayout->addWidget(lutClear_);
    lutLayout->addWidget(lutSave_);
    lutRow_ = lutRow;
    form->addRow(lutRow);
    form->addRow(lutName_);
    form->addRow("LUT amount", lutAmount_);

    connect(lutLoad_, &QPushButton::clicked, this, [this] {
        const QString chosen = QFileDialog::getOpenFileName(panel_, "Open a .cube LUT", {},
                                                            "Cube LUTs (*.cube);;All files (*)");
        if (chosen.isEmpty()) {
            return;
        }
        model::LutRef lut;
        lut.path = chosen.toStdString();
        lut.amount = lutAmount_->value();
        pushLut(lut);
    });
    connect(lutClear_, &QPushButton::clicked, this, [this] { pushLut(model::LutRef{}); });
    connect(lutSave_, &QPushButton::clicked, this, [this] { saveLookAsCube(); });
    connect(lutAmount_, &QDoubleSpinBox::valueChanged, this, [this](double amount) {
        const model::Clip* clip = selectedClip();
        if (filling_ || clip == nullptr || clip->lut.path.empty()) {
            return;
        }
        model::LutRef lut = clip->lut;
        lut.amount = amount;
        pushLut(lut);
    });
}

void ColourGroup::addWheels() {
    // The three wheels. Nine numbers rather than three pucks: the arithmetic
    // is what makes a grade, and a puck is a way of typing two of these at
    // once. The engine is an ASC CDL either way -- see model::ColorWheels --
    // so a circular control can be put in front of exactly these values later
    // without anything behind them moving.
    auto* wheelsBox = new QGroupBox("Wheels", panel_);
    auto* wheelsForm = new QFormLayout(wheelsBox);
    static constexpr const char* kWheelRows[] = {"Shadows", "Midtones", "Highlights"};
    for (int row = 0; row < 3; ++row) {
        auto* line = new QWidget(panel_);
        auto* columns = new QHBoxLayout(line);
        columns->setContentsMargins(0, 0, 0, 0);
        for (int channel = 0; channel < 3; ++channel) {
            const auto slot = static_cast<std::size_t>((row * 3) + channel);
            // Offsets are signed and small; slopes and powers are multipliers
            // around one. Ranges that match what the number means, so dragging
            // one is a grade rather than a search.
            wheels_[slot] = row == 0 ? makeSpin(-1.0, 1.0, 0.01, 3) : makeSpin(0.0, 4.0, 0.01, 3);
            wheels_[slot]->setObjectName(QString("wheel-%1-%2").arg(row).arg(channel));
            columns->addWidget(wheels_[slot]);
            connect(wheels_[slot], &QDoubleSpinBox::valueChanged, this, [this] { pushWheels(); });
        }
        wheelsForm->addRow(QString::fromUtf8(kWheelRows[row]), line);
    }
    wheelsBox_ = wheelsBox;
    form_->addRow(wheelsBox);
}

void ColourGroup::addVignette() {
    // The vignette. In the colour group because that is where somebody reaches
    // for it, even though the arithmetic is geometry -- see model::Vignette.
    vignetteAmount_ = makeSpin(-1.0, 1.0, 0.05, 2);
    vignetteAmount_->setObjectName("vignette-amount");
    vignetteMidpoint_ = makeSpin(0.0, 2.0, 0.05, 2);
    vignetteFeather_ = makeSpin(0.0, 2.0, 0.05, 2);
    vignetteRoundness_ = makeSpin(0.0, 1.0, 0.05, 2);
    form_->addRow("Vignette", vignetteAmount_);
    form_->addRow("  midpoint", vignetteMidpoint_);
    form_->addRow("  feather", vignetteFeather_);
    form_->addRow("  roundness", vignetteRoundness_);
    for (QDoubleSpinBox* spin :
         {vignetteAmount_, vignetteMidpoint_, vignetteFeather_, vignetteRoundness_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { pushVignette(); });
    }
}

QWidget* ColourGroup::curvesWidget() const {
    return curves_;
}

QWidget* ColourGroup::lutWidget() const {
    return lutName_;
}

void ColourGroup::showClipOwnRows(bool visible) {
    for (QWidget* widget :
         {static_cast<QWidget*>(curves_), lutRow_, static_cast<QWidget*>(lutName_),
          static_cast<QWidget*>(lutAmount_), wheelsBox_, static_cast<QWidget*>(vignetteAmount_),
          static_cast<QWidget*>(vignetteMidpoint_), static_cast<QWidget*>(vignetteFeather_),
          static_cast<QWidget*>(vignetteRoundness_)}) {
        if (widget != nullptr) {
            form_->setRowVisible(widget, visible);
        }
    }
}

void ColourGroup::clearControls() {
    curves_->setCurves(model::ToneCurves{});
    curves_->setColorCurves(model::ColorCurves{});
    lutName_->setText("No LUT");
    lutAmount_->setValue(1.0);
    const model::ColorCorrection neutral;
    temperature_->setValue(neutral.temperature);
    tint_->setValue(neutral.tint);
    exposure_->setValue(neutral.exposure);
    contrast_->setValue(neutral.contrast);
    saturation_->setValue(neutral.saturation);
}

void ColourGroup::fillControls(const model::Clip& clip) {
    curves_->setCurves(clip.curves);
    curves_->setColorCurves(clip.colorCurves);
    // The file name, not the path: the path is usually longer than the panel
    // and its useful end is the last part anyway.
    const QString path = QString::fromStdString(clip.lut.path);
    lutName_->setText(path.isEmpty() ? "No LUT" : path.section('/', -1));
    lutName_->setToolTip(path);
    lutAmount_->setValue(clip.lut.amount);
    lutAmount_->setEnabled(!path.isEmpty());
    lutClear_->setEnabled(!path.isEmpty());

    vignetteAmount_->setValue(clip.vignette.amount);
    vignetteMidpoint_->setValue(clip.vignette.midpoint);
    vignetteFeather_->setValue(clip.vignette.feather);
    vignetteRoundness_->setValue(clip.vignette.roundness);

    const model::ColorWheels& wheels = clip.wheels;
    wheels_[0]->setValue(wheels.offsetR);
    wheels_[1]->setValue(wheels.offsetG);
    wheels_[2]->setValue(wheels.offsetB);
    wheels_[3]->setValue(wheels.powerR);
    wheels_[4]->setValue(wheels.powerG);
    wheels_[5]->setValue(wheels.powerB);
    wheels_[6]->setValue(wheels.slopeR);
    wheels_[7]->setValue(wheels.slopeG);
    wheels_[8]->setValue(wheels.slopeB);

    const model::ColorCorrection color = clip.colorAt(position_);
    temperature_->setValue(color.temperature);
    tint_->setValue(color.tint);
    exposure_->setValue(color.exposure);
    contrast_->setValue(color.contrast);
    saturation_->setValue(color.saturation);
}

void ColourGroup::pushColor() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr) {
        return;
    }
    // The same rule as the transform: an animated parameter keeps its static
    // value, because the widget is showing the animated one.
    applyToSelection([this](model::TrackId track, model::ClipId id) -> Result<edit::CommandPtr> {
        const model::Clip* each = clipAt(track, id);
        if (each == nullptr) {
            return Error{ErrorCode::NotFound, "no such clip"};
        }
        const auto staticOr = [each](model::Param param, QDoubleSpinBox* spin) {
            const model::Curve* curve = each->animation.find(param);
            return curve != nullptr && !curve->empty() ? each->parameterValue(param)
                                                       : spin->value();
        };
        model::ColorCorrection color;
        color.temperature = staticOr(model::Param::Temperature, temperature_);
        color.tint = staticOr(model::Param::Tint, tint_);
        color.exposure = staticOr(model::Param::Exposure, exposure_);
        color.contrast = staticOr(model::Param::Contrast, contrast_);
        color.saturation = staticOr(model::Param::Saturation, saturation_);
        return edit::makeSetColorCorrection(*project_, {sequenceId_, track}, id, color);
    });
    emit edited();
}

void ColourGroup::pushColorCurves(const model::ColorCurves& curves, bool committed) {
    if (!writable()) {
        return;
    }
    auto built = edit::makeSetColorCurves(*project_, {sequenceId_, track_}, clip_, curves);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    if (committed) {
        // A drag is one undo step; the next gesture is a new one.
        commands_->breakMerge();
    }
    emit edited();
}

void ColourGroup::pushCurves(const model::ToneCurves& curves, bool committed) {
    if (!writable()) {
        return;
    }
    auto built = edit::makeSetToneCurves(*project_, {sequenceId_, track_}, clip_, curves);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    if (committed) {
        // A drag is one undo step; the next gesture is a new one.
        commands_->breakMerge();
    }
    emit edited();
}

void ColourGroup::pushLut(const model::LutRef& lut) {
    if (commands_ == nullptr || !clip_.isValid()) {
        return;
    }
    auto built = edit::makeSetLut(*project_, {sequenceId_, track_}, clip_, lut);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit rereadWanted();
    emit edited();
}

void ColourGroup::pushVignette() {
    if (!writable()) {
        return;
    }
    model::Vignette vignette;
    vignette.amount = vignetteAmount_->value();
    vignette.midpoint = vignetteMidpoint_->value();
    vignette.feather = vignetteFeather_->value();
    vignette.roundness = vignetteRoundness_->value();

    auto built = edit::makeSetVignette(*project_, {sequenceId_, track_}, clip_, vignette);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit rereadWanted();
    emit edited();
}

void ColourGroup::pushWheels() {
    if (!writable()) {
        return;
    }
    model::ColorWheels wheels;
    wheels.offsetR = wheels_[0]->value();
    wheels.offsetG = wheels_[1]->value();
    wheels.offsetB = wheels_[2]->value();
    wheels.powerR = wheels_[3]->value();
    wheels.powerG = wheels_[4]->value();
    wheels.powerB = wheels_[5]->value();
    wheels.slopeR = wheels_[6]->value();
    wheels.slopeG = wheels_[7]->value();
    wheels.slopeB = wheels_[8]->value();

    auto built = edit::makeSetWheels(*project_, {sequenceId_, track_}, clip_, wheels);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit rereadWanted();
    emit edited();
}

void ColourGroup::saveLookAsCube() {
    const model::Clip* clip = selectedClip();
    const model::Sequence* sequence =
        project_ != nullptr ? project_->findSequence(sequenceId_) : nullptr;
    if (clip == nullptr || sequence == nullptr) {
        return;
    }

    render::LutOmissions omissions;
    auto text = render::bakeCube(*clip, sequence->output().transfer, 33,
                                 clip->name.empty() ? "Look" : clip->name, &omissions);
    if (!text) {
        app::warn(panel_, "Save look", QString::fromStdString(text.error().toString()));
        return;
    }
    if (omissions.any()) {
        const auto answer = QMessageBox::question(
            panel_, "Save look",
            QString::fromStdString(omissions.describe()) + "\n\nWrite it anyway?");
        if (answer != QMessageBox::Yes) {
            return;
        }
    }

    const QString chosen =
        QFileDialog::getSaveFileName(panel_, "Save look", "look.cube", "Cube LUTs (*.cube)");
    if (chosen.isEmpty()) {
        return;
    }
    std::ofstream file{chosen.toStdString(), std::ios::binary | std::ios::trunc};
    if (!file) {
        app::warn(panel_, "Save look", "Could not open that file for writing.");
        return;
    }
    file << *text;
    if (!file) {
        app::warn(panel_, "Save look", "Failed while writing that file.");
    }
}

}  // namespace zaro::app::inspector
