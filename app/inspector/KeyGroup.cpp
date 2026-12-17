#include "inspector/KeyGroup.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <algorithm>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

KeyGroup::KeyGroup(QWidget* panel) : ClipGroup{panel} {
    kind_ = new QComboBox(panel);
    kind_->setObjectName("key-kind");
    kind_->addItem("none", static_cast<int>(model::KeyKind::None));
    kind_->addItem("colour", static_cast<int>(model::KeyKind::Chroma));
    kind_->addItem("brightness", static_cast<int>(model::KeyKind::Luma));
    red_ = makeSpin(0.0, 1.0, 0.05, 3);
    green_ = makeSpin(0.0, 1.0, 0.05, 3);
    blue_ = makeSpin(0.0, 1.0, 0.05, 3);
    tolerance_ = makeSpin(0.0, 1.0, 0.01, 3);
    softness_ = makeSpin(0.0, 1.0, 0.01, 3);
    spill_ = makeSpin(0.0, 1.0, 0.05, 2);
    spill_->setObjectName("key-spill");
    lumaLow_ = makeSpin(0.0, 1.0, 0.01, 3);
    lumaHigh_ = makeSpin(0.0, 1.0, 0.01, 3);
    showMatte_ = new QCheckBox("Show the matte", panel);
    showMatte_->setObjectName("key-matte");

    auto* box = new QGroupBox("Key", panel);
    auto* form = new QFormLayout(box);
    form->addRow("Key", kind_);
    form->addRow("Red", red_);
    form->addRow("Green", green_);
    form->addRow("Blue", blue_);
    form->addRow("Tolerance", tolerance_);
    form->addRow("Softness", softness_);
    form->addRow("Spill", spill_);
    form->addRow("Dark from", lumaLow_);
    form->addRow("Dark to", lumaHigh_);
    form->addRow(showMatte_);
    group_ = box;
    box->setObjectName("inspector-group-key");

    for (QDoubleSpinBox* spin :
         {red_, green_, blue_, tolerance_, softness_, spill_, lumaLow_, lumaHigh_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { push(); });
    }
    connect(kind_, &QComboBox::currentIndexChanged, this, [this] { push(); });
    connect(showMatte_, &QCheckBox::toggled, this, [this] { push(); });
}

void KeyGroup::clearControls() {
    kind_->setCurrentIndex(kind_->findData(static_cast<int>(model::KeyKind::None)));
    showMatte_->setChecked(false);
}

void KeyGroup::fillControls(const model::Clip& clip) {
    const model::Keyer& key = clip.keyer;
    kind_->setCurrentIndex(kind_->findData(static_cast<int>(key.kind)));
    red_->setValue(key.red);
    green_->setValue(key.green);
    blue_->setValue(key.blue);
    tolerance_->setValue(key.tolerance);
    softness_->setValue(key.softness);
    spill_->setValue(key.spill);
    lumaLow_->setValue(key.lumaLow);
    lumaHigh_->setValue(key.lumaHigh);
    showMatte_->setChecked(key.showMatte);
    // A colour key's controls are meaningless on a brightness key and the other
    // way round. Disabled rather than hidden: the panel keeps its shape, so
    // switching kinds does not make everything below jump.
    const bool chroma = key.kind == model::KeyKind::Chroma;
    const bool luma = key.kind == model::KeyKind::Luma;
    for (QDoubleSpinBox* spin : {red_, green_, blue_, tolerance_, softness_, spill_}) {
        spin->setEnabled(chroma);
    }
    lumaLow_->setEnabled(luma);
    lumaHigh_->setEnabled(luma);
    showMatte_->setEnabled(key.isSet());
}

void KeyGroup::push() {
    if (!writable()) {
        return;
    }
    model::Keyer keyer;
    keyer.kind = static_cast<model::KeyKind>(kind_->currentData().toInt());
    keyer.red = red_->value();
    keyer.green = green_->value();
    keyer.blue = blue_->value();
    keyer.tolerance = tolerance_->value();
    keyer.softness = softness_->value();
    keyer.spill = spill_->value();
    keyer.lumaLow = lumaLow_->value();
    // A window that ends before it starts is refused by the operation, which
    // would leave the panel showing a value the clip does not have. Dragging
    // the bottom past the top pushes the top instead.
    keyer.lumaHigh = std::max(lumaHigh_->value(), keyer.lumaLow);
    keyer.showMatte = showMatte_->isChecked();

    auto built = edit::makeSetKeyer(*project_, {sequenceId_, track_}, clip_, keyer);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    // The kind decides which of the rows above are live.
    emit rereadWanted();
    emit edited();
}

}  // namespace zaro::app::inspector
