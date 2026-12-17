#include "inspector/TrackPage.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

TrackPage::TrackPage(QWidget* panel) : QObject{panel} {
    auto* track = new QGroupBox("Track", panel);
    track->setObjectName("inspector-group-track");
    auto* form = new QFormLayout(track);

    name_ = new QLineEdit(panel);
    name_->setObjectName("track-name");
    name_->setPlaceholderText("Unnamed");
    // What the track is *for* -- "Dialogue", "B-roll" -- as distinct from V1
    // or A2, which say where it sits and are not stored at all.
    name_->setToolTip("What this track is for. V1 and A2 say where it sits, and are fixed");
    form->addRow("Name", name_);

    kind_ = new QLabel(QString::fromUtf8("—"), panel);
    kind_->setObjectName("track-kind");
    form->addRow("Kind", kind_);

    muted_ = new QCheckBox("Muted", panel);
    muted_->setObjectName("track-muted");
    form->addRow(muted_);

    locked_ = new QCheckBox("Locked", panel);
    locked_->setObjectName("track-locked");
    locked_->setToolTip("Nothing on this track can be moved, trimmed or changed");
    form->addRow(locked_);

    syncLocked_ = new QCheckBox("Sync lock", panel);
    syncLocked_->setObjectName("track-sync-locked");
    syncLocked_->setToolTip("Ripple edits elsewhere move this track too, keeping it in sync");
    form->addRow(syncLocked_);
    group_ = track;

    // On editing finished rather than per keystroke, for the reason a title's
    // words are: a command per character is one undo step per character, and
    // re-reading the model between each two fights the cursor.
    connect(name_, &QLineEdit::editingFinished, this, [this] { pushName(); });
    connect(muted_, &QCheckBox::toggled, this, [this] { pushState(); });
    for (QCheckBox* box : {locked_, syncLocked_}) {
        connect(box, &QCheckBox::toggled, this, [this] { pushLock(); });
    }

    // The mix side, on the Audio page. Level, balance and solo only: a track's
    // EQ and compressor have a purpose-built editor in the mixer, with a curve
    // to drag and a meter beside it, and a second set of numbered fields for
    // the same six values would be a second thing to keep in step.
    auto* level = new QGroupBox("Track level", panel);
    level->setObjectName("inspector-group-track-level");
    auto* levelForm = new QFormLayout(level);
    gain_ = makeSpin(-96.0, 24.0, 0.5, 2, " dB");
    gain_->setObjectName("track-gain");
    pan_ = makeSpin(-1.0, 1.0, 0.05, 3);
    pan_->setObjectName("track-pan");
    soloed_ = new QCheckBox("Solo", panel);
    soloed_->setObjectName("track-soloed");
    levelForm->addRow("Gain", gain_);
    levelForm->addRow("Pan", pan_);
    levelForm->addRow(soloed_);
    levelGroup_ = level;

    for (QDoubleSpinBox* spin : {gain_, pan_}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { pushState(); });
    }
    connect(soloed_, &QCheckBox::toggled, this, [this] { pushState(); });
}

void TrackPage::bind(const ui::SequenceBinding& binding) {
    project_ = binding.project;
    sequenceId_ = binding.sequence;
    commands_ = binding.commands;
}

const model::Track* TrackPage::selected() const {
    if (project_ == nullptr || !track_.isValid()) {
        return nullptr;
    }
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    return sequence == nullptr ? nullptr : sequence->findTrack(track_);
}

void TrackPage::fill(const model::Track& track) {
    group_->setEnabled(true);
    levelGroup_->setEnabled(true);

    filling_ = true;
    // Only when it differs, so a re-read does not take the cursor back to the
    // start of a name somebody is partway through typing.
    const QString named = QString::fromStdString(track.name());
    if (name_->text() != named) {
        name_->setText(named);
    }
    const bool sound = track.kind() == model::TrackKind::Audio;
    kind_->setText(sound ? "Sound" : "Picture");
    // What muting a track means depends on what is on it, and "muted" for a
    // picture track is a word for something nobody can hear.
    muted_->setText(sound ? "Muted" : "Hidden");
    muted_->setChecked(track.isMuted());
    locked_->setChecked(track.isLocked());
    syncLocked_->setChecked(track.isSyncLocked());
    soloed_->setChecked(track.isSoloed());
    gain_->setValue(track.gainDb());
    pan_->setValue(track.pan());
    filling_ = false;
}

void TrackPage::pushState() {
    if (filling_ || commands_ == nullptr || !track_.isValid()) {
        return;
    }
    const model::Track* track = selected();
    if (track == nullptr) {
        return;
    }
    edit::TrackState state;
    state.muted = muted_->isChecked();
    state.soloed = soloed_->isChecked();
    state.gainDb = gain_->value();
    state.pan = pan_->value();
    auto built = edit::makeSetTrackState(*project_, sequenceId_, track_, state);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
}

void TrackPage::pushLock() {
    if (filling_ || commands_ == nullptr || !track_.isValid()) {
        return;
    }
    auto built = edit::makeSetTrackLock(*project_, sequenceId_, track_, locked_->isChecked(),
                                        syncLocked_->isChecked());
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit edited();
}

void TrackPage::pushName() {
    if (filling_ || commands_ == nullptr || !track_.isValid()) {
        return;
    }
    const model::Track* track = selected();
    if (track == nullptr || track->name() == name_->text().toStdString()) {
        return;
    }
    auto built = edit::makeRenameTrack(*project_, sequenceId_, track_, name_->text().toStdString());
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit edited();
}

}  // namespace zaro::app::inspector
