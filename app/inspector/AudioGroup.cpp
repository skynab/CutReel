#include "inspector/AudioGroup.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/render/Ducking.h"

#include "inspector/Fields.h"
#include "inspector/ParamRows.h"

namespace zaro::app::inspector {

AudioGroup::AudioGroup(QWidget* panel, ParamRows& rows) : ClipGroup{panel} {
    gain_ = makeSpin(-96.0, 24.0, 0.5, 2, " dB");
    pan_ = makeSpin(-1.0, 1.0, 0.05, 3);

    auto* audio = new QGroupBox("Audio", panel);
    auto* form = new QFormLayout(audio);
    rows.add(form, "Gain", model::Param::GainDb, gain_);
    rows.add(form, "Pan", model::Param::Pan, pan_);

    role_ = new QComboBox(panel);
    role_->setObjectName("audio-role");
    for (const model::AudioRole kind : model::allAudioRoles()) {
        role_->addItem(QString::fromUtf8(model::toString(kind)), static_cast<int>(kind));
    }
    form->addRow("Role", role_);
    duck_ = new QPushButton("Duck under dialogue", panel);
    duck_->setObjectName("duck-under-dialogue");
    duck_->setToolTip("Write volume keyframes that keep this clip out of the way of speech");
    form->addRow(duck_);
    connect(role_, &QComboBox::currentIndexChanged, this, [this] { pushRole(); });
    connect(duck_, &QPushButton::clicked, this, [this] { duckUnderDialogue(); });
    group_ = audio;
    audio->setObjectName("inspector-group-audio");
}

void AudioGroup::setLevel(double gainDb, double pan) {
    gain_->setValue(gainDb);
    pan_->setValue(pan);
}

void AudioGroup::clearControls() {
    role_->setCurrentIndex(role_->findData(static_cast<int>(model::AudioRole::Unassigned)));
    gain_->setValue(0.0);
    pan_->setValue(0.0);
}

void AudioGroup::fillControls(const model::Clip& clip) {
    role_->setCurrentIndex(role_->findData(static_cast<int>(clip.role)));
    // Ducking is for a bed that has to get out of the way; a clip that is
    // itself the dialogue has nothing to duck under.
    duck_->setEnabled(audio_ != nullptr && clip.role != model::AudioRole::Unassigned &&
                      clip.role != model::AudioRole::Dialogue);
    gain_->setValue(clip.gainDbAt(position_));
    pan_->setValue(clip.panAt(position_));
}

void AudioGroup::pushLevel() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr) {
        return;
    }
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
        return edit::makeSetClipAudio(*project_, {sequenceId_, track}, id,
                                      staticOr(model::Param::GainDb, gain_),
                                      staticOr(model::Param::Pan, pan_));
    });
    emit edited();
}

void AudioGroup::pushRole() {
    if (!writable()) {
        return;
    }
    const auto role = static_cast<model::AudioRole>(role_->currentData().toInt());
    applyToSelection([this, role](model::TrackId track, model::ClipId id) {
        return edit::makeSetAudioRole(*project_, {sequenceId_, track}, id, role);
    });
    commands_->breakMerge();
    emit rereadWanted();
    emit edited();
}

void AudioGroup::duckUnderDialogue() {
    const model::Clip* clip = selectedClip();
    const model::Sequence* sequence =
        project_ != nullptr ? project_->findSequence(sequenceId_) : nullptr;
    if (clip == nullptr || sequence == nullptr || audio_ == nullptr || commands_ == nullptr) {
        return;
    }
    auto curve = render::duckingCurve(*sequence, *clip, *audio_);
    if (!curve) {
        return;
    }
    auto built =
        edit::makeSetCurve(*project_, {sequenceId_, track_}, clip_, model::Param::GainDb, *curve);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit rereadWanted();
    emit keyframesChanged();
    emit edited();
}

}  // namespace zaro::app::inspector
