#include "inspector/SecondaryGroup.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "HueBand.h"
#include "inspector/Fields.h"

namespace zaro::app::inspector {

SecondaryGroup::SecondaryGroup(QWidget* panel) : ClipGroup{panel} {
    qualifierOn_ = new QCheckBox("Key a colour range", panel);
    qualifierOn_->setObjectName("qualifier-enabled");
    showMask_ = new QCheckBox("Show mask", panel);
    showMask_->setObjectName("qualifier-show-mask");
    hueBand_ = new HueBand(panel);
    hueCentre_ = makeSpin(0.0, 360.0, 5.0, 1, QString::fromUtf8("°"));
    hueWidth_ = makeSpin(0.0, 360.0, 5.0, 1, QString::fromUtf8("°"));
    hueSoftness_ = makeSpin(0.0, 180.0, 5.0, 1, QString::fromUtf8("°"));
    satLow_ = makeSpin(0.0, 1.0, 0.05, 3);
    satHigh_ = makeSpin(0.0, 1.0, 0.05, 3);
    lumaLow_ = makeSpin(0.0, 1.0, 0.05, 3);
    lumaHigh_ = makeSpin(0.0, 1.0, 0.05, 3);
    lumaHigh_->setObjectName("qualifier-luma-high");
    temperature_ = makeSpin(-100.0, 100.0, 1.0, 1);
    exposure_ = makeSpin(-6.0, 6.0, 0.1, 2, " EV");
    saturation_ = makeSpin(0.0, 200.0, 1.0, 1);

    auto* box = new QGroupBox("Secondary", panel);
    auto* form = new QFormLayout(box);
    form->addRow(qualifierOn_);
    form->addRow(showMask_);
    form->addRow(hueBand_);
    form->addRow("Hue", hueCentre_);
    form->addRow("Hue width", hueWidth_);
    form->addRow("Hue softness", hueSoftness_);
    form->addRow("Sat from", satLow_);
    form->addRow("Sat to", satHigh_);
    form->addRow("Luma from", lumaLow_);
    form->addRow("Luma to", lumaHigh_);
    form->addRow("Temperature", temperature_);
    form->addRow("Exposure", exposure_);
    form->addRow("Saturation", saturation_);
    group_ = box;
    box->setObjectName("inspector-group-secondary");

    for (QDoubleSpinBox* spin : {hueCentre_, hueWidth_, hueSoftness_, satLow_, satHigh_, lumaLow_,
                                 lumaHigh_, temperature_, exposure_, saturation_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { push(); });
    }
    for (QCheckBox* check : {qualifierOn_, showMask_}) {
        connect(check, &QCheckBox::toggled, this, [this] { push(); });
    }
    connect(hueBand_, &HueBand::centreChanged, this, [this](double centre) {
        if (filling_) {
            return;
        }
        hueCentre_->setValue(centre);  // which pushes on its own
    });
}

void SecondaryGroup::clearControls() {
    const model::Secondary blank;
    qualifierOn_->setChecked(false);
    showMask_->setChecked(false);
    hueCentre_->setValue(blank.qualifier.hueCentre);
    hueWidth_->setValue(blank.qualifier.hueWidth);
    hueSoftness_->setValue(blank.qualifier.hueSoftness);
    satLow_->setValue(blank.qualifier.saturationLow);
    satHigh_->setValue(blank.qualifier.saturationHigh);
    lumaLow_->setValue(blank.qualifier.lumaLow);
    lumaHigh_->setValue(blank.qualifier.lumaHigh);
    temperature_->setValue(blank.correction.temperature);
    exposure_->setValue(blank.correction.exposure);
    saturation_->setValue(blank.correction.saturation);
}

void SecondaryGroup::fillControls(const model::Clip& clip) {
    const model::Secondary& keyed = clip.secondary;
    qualifierOn_->setChecked(keyed.qualifier.enabled);
    showMask_->setChecked(keyed.showMask);
    hueCentre_->setValue(keyed.qualifier.hueCentre);
    hueWidth_->setValue(keyed.qualifier.hueWidth);
    hueSoftness_->setValue(keyed.qualifier.hueSoftness);
    satLow_->setValue(keyed.qualifier.saturationLow);
    satHigh_->setValue(keyed.qualifier.saturationHigh);
    lumaLow_->setValue(keyed.qualifier.lumaLow);
    lumaHigh_->setValue(keyed.qualifier.lumaHigh);
    temperature_->setValue(keyed.correction.temperature);
    exposure_->setValue(keyed.correction.exposure);
    saturation_->setValue(keyed.correction.saturation);
    hueBand_->setWindow(keyed.qualifier.hueCentre, keyed.qualifier.hueWidth,
                        keyed.qualifier.hueSoftness);
}

model::Secondary SecondaryGroup::fromControls() const {
    model::Secondary out;
    out.qualifier.enabled = qualifierOn_->isChecked();
    out.showMask = showMask_->isChecked();
    out.qualifier.hueCentre = hueCentre_->value();
    out.qualifier.hueWidth = hueWidth_->value();
    out.qualifier.hueSoftness = hueSoftness_->value();
    out.qualifier.saturationLow = satLow_->value();
    out.qualifier.saturationHigh = satHigh_->value();
    out.qualifier.lumaLow = lumaLow_->value();
    out.qualifier.lumaHigh = lumaHigh_->value();
    // Softness for saturation and luma is not exposed: two more spin boxes for
    // a number nobody reaches for, when the default already keeps the edge from
    // stepping. It stays in the model, and in the file.
    const model::HslQualifier defaults;
    out.qualifier.saturationSoftness = defaults.saturationSoftness;
    out.qualifier.lumaSoftness = defaults.lumaSoftness;

    out.correction.temperature = temperature_->value();
    out.correction.exposure = exposure_->value();
    out.correction.saturation = saturation_->value();
    return out;
}

void SecondaryGroup::push() {
    if (!writable()) {
        return;
    }
    const model::Secondary secondary = fromControls();
    auto built = edit::makeSetSecondary(*project_, {sequenceId_, track_}, clip_, secondary);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    hueBand_->setWindow(secondary.qualifier.hueCentre, secondary.qualifier.hueWidth,
                        secondary.qualifier.hueSoftness);
    emit edited();
}

}  // namespace zaro::app::inspector
