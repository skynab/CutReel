#include "inspector/ProcessingGroup.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

ProcessingGroup::ProcessingGroup(QWidget* panel) : ClipGroup{panel} {
    auto* processing = new QGroupBox("Repair", panel);
    processing->setObjectName("inspector-group-processing");
    auto* form = new QFormLayout(processing);

    eqOn_ = new QCheckBox("Filter", panel);
    eqOn_->setObjectName("clip-eq-on");
    eqOn_->setToolTip("Take the bottom, the top, or one frequency out of this clip alone");
    form->addRow(eqOn_);

    // Hertz, wide open at both ends, and zero means "not filtering" rather
    // than "filtering at DC" -- which is what `AudioEq` already says a zero is.
    highPass_ = makeSpin(0.0, 20000.0, 10.0, 0, " Hz");
    highPass_->setObjectName("clip-highpass");
    highPass_->setToolTip("Everything below this is removed. 0 leaves the bottom alone");
    lowPass_ = makeSpin(0.0, 20000.0, 10.0, 0, " Hz");
    lowPass_->setObjectName("clip-lowpass");
    lowPass_->setToolTip("Everything above this is removed. 0 leaves the top alone");
    peakHz_ = makeSpin(20.0, 20000.0, 10.0, 0, " Hz");
    peakHz_->setObjectName("clip-peak-hz");
    peakGain_ = makeSpin(-24.0, 24.0, 0.5, 1, " dB");
    peakGain_->setObjectName("clip-peak-gain");
    peakQ_ = makeSpin(0.1, 12.0, 0.1, 2);
    peakQ_->setObjectName("clip-peak-q");
    peakQ_->setToolTip("How narrow the bell is. Higher is narrower");
    form->addRow("High pass", highPass_);
    form->addRow("Low pass", lowPass_);
    form->addRow("Bell at", peakHz_);
    form->addRow("Bell gain", peakGain_);
    form->addRow("Bell Q", peakQ_);

    compressorOn_ = new QCheckBox("Compress", panel);
    compressorOn_->setObjectName("clip-compressor-on");
    compressorOn_->setToolTip("Hold this clip down when it gets loud");
    form->addRow(compressorOn_);

    threshold_ = makeSpin(-60.0, 0.0, 0.5, 1, " dB");
    threshold_->setObjectName("clip-threshold");
    ratio_ = makeSpin(1.0, 20.0, 0.5, 2, ":1");
    ratio_->setObjectName("clip-ratio");
    attack_ = makeSpin(0.1, 200.0, 1.0, 1, " ms");
    attack_->setObjectName("clip-attack");
    release_ = makeSpin(1.0, 2000.0, 10.0, 0, " ms");
    release_->setObjectName("clip-release");
    makeup_ = makeSpin(-12.0, 24.0, 0.5, 1, " dB");
    makeup_->setObjectName("clip-makeup");
    form->addRow("Threshold", threshold_);
    form->addRow("Ratio", ratio_);
    form->addRow("Attack", attack_);
    form->addRow("Release", release_);
    form->addRow("Makeup", makeup_);

    group_ = processing;

    for (QDoubleSpinBox* spin : {highPass_, lowPass_, peakHz_, peakGain_, peakQ_, threshold_,
                                 ratio_, attack_, release_, makeup_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { push(); });
    }
    for (QCheckBox* box : {eqOn_, compressorOn_}) {
        connect(box, &QCheckBox::toggled, this, [this] { push(); });
    }
}

void ProcessingGroup::clearControls() {
    const model::AudioEq noEq;
    const model::Compressor noCompressor;
    eqOn_->setChecked(false);
    highPass_->setValue(noEq.highPassHz);
    lowPass_->setValue(noEq.lowPassHz);
    peakHz_->setValue(noEq.peakHz);
    peakGain_->setValue(noEq.peakGainDb);
    peakQ_->setValue(noEq.peakQ);
    compressorOn_->setChecked(false);
    threshold_->setValue(noCompressor.thresholdDb);
    ratio_->setValue(noCompressor.ratio);
    attack_->setValue(noCompressor.attackMs);
    release_->setValue(noCompressor.releaseMs);
    makeup_->setValue(noCompressor.makeupDb);
}

void ProcessingGroup::fillControls(const model::Clip& clip) {
    eqOn_->setChecked(clip.eq.enabled);
    highPass_->setValue(clip.eq.highPassHz);
    lowPass_->setValue(clip.eq.lowPassHz);
    peakHz_->setValue(clip.eq.peakHz);
    peakGain_->setValue(clip.eq.peakGainDb);
    peakQ_->setValue(clip.eq.peakQ);
    compressorOn_->setChecked(clip.compressor.enabled);
    threshold_->setValue(clip.compressor.thresholdDb);
    ratio_->setValue(clip.compressor.ratio);
    attack_->setValue(clip.compressor.attackMs);
    release_->setValue(clip.compressor.releaseMs);
    makeup_->setValue(clip.compressor.makeupDb);
}

void ProcessingGroup::push() {
    if (!writable()) {
        return;
    }
    model::AudioEq eq;
    eq.enabled = eqOn_->isChecked();
    eq.highPassHz = highPass_->value();
    eq.lowPassHz = lowPass_->value();
    eq.peakHz = peakHz_->value();
    eq.peakGainDb = peakGain_->value();
    eq.peakQ = peakQ_->value();

    model::Compressor compressor;
    compressor.enabled = compressorOn_->isChecked();
    compressor.thresholdDb = threshold_->value();
    compressor.ratio = ratio_->value();
    compressor.attackMs = attack_->value();
    compressor.releaseMs = release_->value();
    compressor.makeupDb = makeup_->value();

    applyToSelection([this, eq, compressor](model::TrackId track, model::ClipId id) {
        return edit::makeSetClipProcessing(*project_, {sequenceId_, track}, id, eq, compressor);
    });
    emit edited();
}

}  // namespace zaro::app::inspector
