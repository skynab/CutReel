#include "inspector/AnglesGroup.h"

#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <algorithm>
#include <cstdint>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

AnglesGroup::AnglesGroup(QWidget* panel) : ClipGroup{panel} {
    auto* angles = new QGroupBox("Angles", panel);
    angles->setObjectName("inspector-group-angles");
    auto* form = new QFormLayout(angles);

    list_ = new QListWidget(panel);
    list_->setObjectName("angle-list");
    form->addRow(list_);

    switch_ = new QPushButton("Cut to this angle", panel);
    switch_->setObjectName("angle-switch");
    switch_->setToolTip("Cut the clip at the playhead; the part after it plays the chosen angle");
    form->addRow(switch_);

    // Seconds rather than frames. An angle's offset is how far into its own
    // material the group's zero point is, and that is worked out from timecode
    // or by ear -- neither of which is counted in the sequence's frames.
    offset_ = makeSpin(-86400.0, 86400.0, 0.1, 3, " s");
    offset_->setObjectName("angle-offset");
    offset_->setToolTip("How far into this camera's own material the group's zero point is");
    form->addRow("Offset", offset_);

    group_ = angles;

    connect(list_, &QListWidget::currentRowChanged, this, [this] { showAngles(); });
    connect(switch_, &QPushButton::clicked, this, [this] { switchToAngle(); });
    connect(offset_, &QDoubleSpinBox::valueChanged, this, [this] { pushOffset(); });
}

void AnglesGroup::clearControls() {
    list_->clear();
}

void AnglesGroup::fillControls(const model::Clip& clip) {
    if (clip.isMulticam()) {
        showAngles();
    }
}

void AnglesGroup::showAngles() {
    const model::Clip* clip = selectedClip();
    if (clip == nullptr || !clip->isMulticam()) {
        return;
    }
    const auto live = static_cast<std::size_t>(
        clip->activeAngle >= 0 && static_cast<std::size_t>(clip->activeAngle) < clip->angles.size()
            ? clip->activeAngle
            : 0);

    // Rebuilt only when the list is describing a different clip. Refilling it
    // on every read would take the row somebody had picked away from them --
    // the panel re-reads the model whenever the playhead moves.
    const bool rebuild = static_cast<std::size_t>(list_->count()) != clip->angles.size();
    const int wanted = rebuild ? static_cast<int>(live) : list_->currentRow();

    const QSignalBlocker blockList{list_};
    if (rebuild) {
        list_->clear();
        for (std::size_t i = 0; i < clip->angles.size(); ++i) {
            list_->addItem(QString{});
        }
    }
    for (std::size_t i = 0; i < clip->angles.size(); ++i) {
        const model::Clip::Angle& angle = clip->angles[i];
        const QString name = angle.name.empty() ? QString("Angle %1").arg(i + 1)
                                                : QString::fromStdString(angle.name);
        // The live one is marked in the text rather than by the selection,
        // because the selection is what somebody is *about* to do and the mark
        // is what the clip is already doing. Using one for both would mean
        // looking at a row could not tell you which.
        list_->item(static_cast<int>(i))
            ->setText(QString("%1  %2").arg(
                i == live ? QString::fromUtf8("●") : QString::fromUtf8("○"), name));
    }
    if (list_->currentRow() != wanted) {
        list_->setCurrentRow(wanted);
    }
    if (rebuild && list_->count() > 0) {
        // Tall enough for the cameras there are, up to six -- measured from a
        // row the list has actually laid out rather than from the font, which
        // is smaller than a row by however much the style puts around it. Six
        // because the panel is a column and the rest of it has to stay
        // reachable; past that the list scrolls.
        const int row = list_->sizeHintForRow(0);
        const int rows = std::min(list_->count(), 6);
        list_->setFixedHeight((row * rows) + (2 * list_->frameWidth()) + 4);
    }

    const int row = list_->currentRow();
    const bool picked = row >= 0 && static_cast<std::size_t>(row) < clip->angles.size();
    offset_->setEnabled(picked);
    // Switching to the angle that is already live is refused by the operation,
    // so the button says so rather than letting somebody find out.
    switch_->setEnabled(picked && static_cast<std::size_t>(row) != live &&
                        clip->timelineRange.contains(position_));
    if (picked) {
        const QSignalBlocker blockOffset{offset_};
        offset_->setValue(clip->angles[static_cast<std::size_t>(row)].offset.toSecondsDouble());
    }
}

void AnglesGroup::pushOffset() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    const int row = list_->currentRow();
    if (clip == nullptr || row < 0 || static_cast<std::size_t>(row) >= clip->angles.size()) {
        return;
    }
    // At the sequence's rate, because that is the timebase the offset is used
    // against when the angle is read.
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    const time::Rational rate =
        sequence != nullptr ? sequence->frameRate() : clip->timelineRange.start().rate();
    const time::RationalTime offset =
        time::RationalTime::fromSeconds(time::Rational::approximate(offset_->value()), rate);

    auto built = edit::makeSetAngleOffsets(*project_, {sequenceId_, track_}, clip_,
                                           {{static_cast<std::int32_t>(row), offset}});
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
}

void AnglesGroup::switchToAngle() {
    if (commands_ == nullptr || !clip_.isValid()) {
        return;
    }
    const int row = list_->currentRow();
    if (row < 0) {
        return;
    }
    auto built = edit::makeSwitchAngle(*project_, {sequenceId_, track_}, clip_,
                                       static_cast<std::int32_t>(row), position_);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    // The selection keeps the part *before* the cut, which still plays the
    // angle it did -- so the list is right to go on showing that one as live.
    // Switching at the very first frame is not a cut at all and changes the
    // whole clip, which the re-read picks up either way.
    emit rereadWanted();
    emit edited();
}

}  // namespace zaro::app::inspector
