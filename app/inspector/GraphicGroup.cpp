#include "inspector/GraphicGroup.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <cmath>
#include <cstdint>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

GraphicGroup::GraphicGroup(QWidget* panel) : ClipGroup{panel} {
    kind_ = new QComboBox(panel);
    kind_->setObjectName("shape-kind");
    // Text is in the list even though the Kind row is hidden for a title, so
    // that `findData` finds it. Without it the combo went to index -1 on a
    // title and the next edit to any field read that back as GraphicKind::None
    // -- which unset the graphic and deleted the title.
    for (const model::GraphicKind kind :
         {model::GraphicKind::Rectangle, model::GraphicKind::Ellipse, model::GraphicKind::Text}) {
        kind_->addItem(QString::fromUtf8(model::toString(kind)), static_cast<int>(kind));
    }
    width_ = makeSpin(0.0, 20000.0, 10.0, 1, " px");
    height_ = makeSpin(0.0, 20000.0, 10.0, 1, " px");
    corner_ = makeSpin(0.0, 5000.0, 5.0, 1, " px");
    feather_ = makeSpin(0.0, 2000.0, 2.0, 1, " px");
    red_ = makeSpin(0.0, 1.0, 0.05, 3);
    green_ = makeSpin(0.0, 1.0, 0.05, 3);
    blue_ = makeSpin(0.0, 1.0, 0.05, 3);
    alpha_ = makeSpin(0.0, 1.0, 0.05, 3);
    alpha_->setObjectName("shape-alpha");
    alpha_->setToolTip("How much of the shape is there, rather than how bright it is");

    auto* graphic = new QGroupBox("Shape", panel);
    auto* form = new QFormLayout(graphic);
    form_ = form;
    form->addRow("Kind", kind_);
    form->addRow("Width", width_);
    form->addRow("Height", height_);
    form->addRow("Corner", corner_);
    form->addRow("Feather", feather_);
    form->addRow("Red", red_);
    form->addRow("Green", green_);
    form->addRow("Blue", blue_);
    form->addRow("Alpha", alpha_);

    // Responsive timing lives with the shape because it is a title's problem:
    // a graphic is the thing whose animation has a beginning and an end that
    // are supposed to stay put while the middle takes up the slack.
    intro_ = makeSpin(0.0, 60.0, 0.1, 2, " s");
    intro_->setObjectName("responsive-intro");
    outro_ = makeSpin(0.0, 60.0, 0.1, 2, " s");
    outro_->setObjectName("responsive-outro");
    intro_->setToolTip("Keep this much of the animation glued to the start of the clip");
    outro_->setToolTip("Keep this much of the animation glued to the end of the clip");
    form->addRow("Intro", intro_);
    form->addRow("Outro", outro_);
    for (QDoubleSpinBox* spin : {intro_, outro_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { pushResponsive(); });
    }
    group_ = graphic;
    graphic->setObjectName("inspector-group-shape");

    for (QDoubleSpinBox* spin : {width_, height_, corner_, feather_, red_, green_, blue_, alpha_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { push(); });
    }
    connect(kind_, &QComboBox::currentIndexChanged, this, [this] { push(); });
}

void GraphicGroup::showAsShape(bool shape) {
    for (QWidget* widget : {static_cast<QWidget*>(kind_), static_cast<QWidget*>(corner_),
                            static_cast<QWidget*>(feather_)}) {
        form_->setRowVisible(widget, shape);
    }
    if (auto* box = qobject_cast<QGroupBox*>(group_)) {
        box->setTitle(shape ? "Shape" : "Box");
    }
}

void GraphicGroup::fillControls(const model::Clip& clip) {
    if (!clip.graphic.isSet()) {
        return;
    }
    kind_->setCurrentIndex(kind_->findData(static_cast<int>(clip.graphic.kind)));
    width_->setValue(clip.graphic.width);
    height_->setValue(clip.graphic.height);
    corner_->setValue(clip.graphic.cornerRadius);
    feather_->setValue(clip.graphic.feather);
    red_->setValue(clip.graphic.red);
    green_->setValue(clip.graphic.green);
    blue_->setValue(clip.graphic.blue);
    alpha_->setValue(clip.graphic.alpha);
    intro_->setValue(clip.responsive.intro.toSecondsDouble());
    outro_->setValue(clip.responsive.outro.toSecondsDouble());
}

void GraphicGroup::push() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr || !clip->graphic.isSet()) {
        return;
    }
    model::Graphic graphic = clip->graphic;
    // Only if the list is actually on something. An index of -1 hands back an
    // invalid QVariant, whose toInt() is 0 -- GraphicKind::None -- so a combo
    // that had nothing selected would unset the graphic and delete the clip's
    // picture on the next edit to any other field.
    const QVariant chosen = kind_->currentData();
    if (chosen.isValid()) {
        graphic.kind = static_cast<model::GraphicKind>(chosen.toInt());
    }
    graphic.width = width_->value();
    graphic.height = height_->value();
    graphic.cornerRadius = corner_->value();
    graphic.feather = feather_->value();
    graphic.red = red_->value();
    graphic.green = green_->value();
    graphic.blue = blue_->value();
    graphic.alpha = alpha_->value();

    auto built = edit::makeSetGraphic(*project_, {sequenceId_, track_}, clip_, graphic);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
}

void GraphicGroup::pushResponsive() {
    const model::Clip* clip = selectedClip();
    if (filling_ || clip == nullptr || commands_ == nullptr) {
        return;
    }
    // Whole frames: a protected stretch that ended between two frames would
    // be a boundary nothing on the timeline could line up with.
    const auto rate = clip->sourceRange.duration().rate();
    const auto frames = [&rate](double seconds) {
        return time::RationalTime{
            static_cast<std::int64_t>(std::llround(seconds * rate.toDouble())), rate};
    };
    auto built = edit::makeSetResponsive(*project_, {sequenceId_, track_}, clip_,
                                         frames(intro_->value()), frames(outro_->value()));
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
}

}  // namespace zaro::app::inspector
