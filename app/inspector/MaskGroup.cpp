#include "inspector/MaskGroup.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/render/PathRaster.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

MaskGroup::MaskGroup(QWidget* panel) : ClipGroup{panel} {
    shape_ = new QComboBox(panel);
    shape_->setObjectName("mask-shape");
    shape_->addItem("none", static_cast<int>(model::MaskShape::None));
    shape_->addItem("rectangle", static_cast<int>(model::MaskShape::Rectangle));
    shape_->addItem("ellipse", static_cast<int>(model::MaskShape::Ellipse));
    width_ = makeSpin(0.0, 20000.0, 10.0, 1, " px");
    height_ = makeSpin(0.0, 20000.0, 10.0, 1, " px");
    x_ = makeSpin(-20000.0, 20000.0, 10.0, 1, " px");
    y_ = makeSpin(-20000.0, 20000.0, 10.0, 1, " px");
    corner_ = makeSpin(0.0, 5000.0, 5.0, 1, " px");
    feather_ = makeSpin(0.0, 2000.0, 2.0, 1, " px");
    inverted_ = new QCheckBox("Inverted", panel);
    inverted_->setObjectName("mask-inverted");

    auto* box = new QGroupBox("Mask", panel);
    auto* form = new QFormLayout(box);
    form->addRow("Shape", shape_);
    form->addRow("Width", width_);
    form->addRow("Height", height_);
    form->addRow("Centre X", x_);
    form->addRow("Centre Y", y_);
    form->addRow("Corner", corner_);
    form->addRow("Feather", feather_);
    form->addRow(inverted_);
    toPath_ = new QPushButton("Convert to path", panel);
    toPath_->setObjectName("mask-to-path");
    toPath_->setToolTip("Turn this shape into points you can drag on the picture");
    form->addRow(toPath_);
    connect(toPath_, &QPushButton::clicked, this, [this] { convertToPath(); });
    draw_ = new QPushButton("Draw path", panel);
    draw_->setObjectName("mask-draw");
    draw_->setCheckable(true);
    draw_->setToolTip(
        "Click on the picture to lay down points; click the first one again to close");
    form->addRow(draw_);
    connect(draw_, &QPushButton::toggled, this, [this](bool on) { emit drawRequested(on); });
    follow_ = new QPushButton("Track mask", panel);
    follow_->setObjectName("mask-track");
    follow_->setToolTip("Follow what the mask is on through the rest of the clip");
    form->addRow(follow_);
    connect(follow_, &QPushButton::clicked, this, [this] { emit trackRequested(); });
    group_ = box;
    box->setObjectName("inspector-group-mask");

    for (QDoubleSpinBox* spin : {width_, height_, x_, y_, corner_, feather_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { push(); });
    }
    connect(shape_, &QComboBox::currentIndexChanged, this, [this] { push(); });
    connect(inverted_, &QCheckBox::toggled, this, [this] { push(); });
}

void MaskGroup::setDrawing(bool drawing) {
    if (draw_->isChecked() != drawing) {
        draw_->setChecked(drawing);
    }
}

void MaskGroup::fillControls(const model::Clip& clip) {
    shape_->setCurrentIndex(shape_->findData(static_cast<int>(clip.mask.shape)));
    width_->setValue(clip.mask.width);
    height_->setValue(clip.mask.height);
    x_->setValue(clip.mask.centreX);
    y_->setValue(clip.mask.centreY);
    corner_->setValue(clip.mask.cornerRadius);
    feather_->setValue(clip.mask.feather);
    inverted_->setChecked(clip.mask.inverted);
    // Nothing to convert from without a shape, and nothing to convert *to*
    // once it is already a path.
    toPath_->setEnabled(clip.mask.isSet() && clip.mask.shape != model::MaskShape::Path);
    draw_->setEnabled(true);
    follow_->setEnabled(clip.mask.isSet());
}

void MaskGroup::convertToPath() {
    const model::Clip* selected = selectedClip();
    if (selected == nullptr || commands_ == nullptr || !selected->mask.isSet()) {
        return;
    }
    model::Mask converted = selected->mask;
    converted.path = render::pathForShape(selected->mask);
    if (!converted.path.isSet()) {
        return;
    }
    converted.shape = model::MaskShape::Path;

    auto built = edit::makeSetMask(*project_, {sequenceId_, track_}, clip_, converted);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit rereadWanted();
    emit edited();
}

void MaskGroup::push() {
    if (!writable()) {
        return;
    }
    model::Mask mask;
    mask.shape = static_cast<model::MaskShape>(shape_->currentData().toInt());
    mask.width = width_->value();
    mask.height = height_->value();
    mask.centreX = x_->value();
    mask.centreY = y_->value();
    mask.cornerRadius = corner_->value();
    mask.feather = feather_->value();
    mask.inverted = inverted_->isChecked();

    auto built = edit::makeSetMask(*project_, {sequenceId_, track_}, clip_, mask);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
}

}  // namespace zaro::app::inspector
