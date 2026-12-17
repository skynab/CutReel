#include "inspector/TransitionPage.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QPushButton>
#include <cmath>
#include <cstdint>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

TransitionPage::TransitionPage(QWidget* panel) : QObject{panel} {
    auto* box = new QGroupBox("Transition", panel);
    box->setObjectName("inspector-group-transition");
    auto* form = new QFormLayout(box);
    form_ = form;

    // A list, not a grid of pictures. Every other enum in this panel is a
    // combo -- the blend mode, the key, the shape, the audio role -- and one
    // control drawn differently because its options happen to be visual would
    // be the only one of its kind here, sized and styled on its own.
    kind_ = new QComboBox(panel);
    kind_->setObjectName("transition-kind");
    kind_->addItem("Cross dissolve", static_cast<int>(model::TransitionKind::CrossDissolve));
    kind_->addItem("Wipe", static_cast<int>(model::TransitionKind::Wipe));
    kind_->addItem("Slide", static_cast<int>(model::TransitionKind::Slide));
    kind_->addItem("Push", static_cast<int>(model::TransitionKind::Push));
    kind_->addItem("Iris", static_cast<int>(model::TransitionKind::Iris));
    kind_->addItem("Zoom", static_cast<int>(model::TransitionKind::Zoom));
    kind_->addItem("Dip to black", static_cast<int>(model::TransitionKind::DipToBlack));
    form->addRow("Type", kind_);

    // One word for both kinds, as the model has it: a wipe to the right
    // uncovers from the left and a slide to the right enters from the left, so
    // somebody who has chosen a direction for one already knows what it does
    // for the other.
    direction_ = new QComboBox(panel);
    direction_->setObjectName("transition-direction");
    direction_->addItem("Right", static_cast<int>(model::TransitionDirection::Right));
    direction_->addItem("Left", static_cast<int>(model::TransitionDirection::Left));
    direction_->addItem("Down", static_cast<int>(model::TransitionDirection::Down));
    direction_->addItem("Up", static_cast<int>(model::TransitionDirection::Up));
    form->addRow("Direction", direction_);

    // A fraction of the distance the edge travels, so the same number reads
    // the same on a wide frame and a tall one. At 1 the ramp is as wide as the
    // frame, which is a wipe most of the way to a dissolve -- an odd thing to
    // want, but the honest end of the range rather than a cap chosen by eye.
    softness_ = makeSpin(0.0, 1.0, 0.05, 2);
    softness_->setObjectName("transition-softness");
    softness_->setToolTip("How soft the travelling edge is. 0 is a hard line");
    form->addRow("Softness", softness_);

    // Applies to every kind, unlike the two above: pacing is a property of the
    // blend rather than of the shape it makes, which is also why it is applied
    // where the sound can see it.
    easing_ = new QComboBox(panel);
    easing_->setObjectName("transition-easing");
    easing_->addItem("Constant", static_cast<int>(model::TransitionEasing::Linear));
    easing_->addItem("Slow to start", static_cast<int>(model::TransitionEasing::In));
    easing_->addItem("Slow to finish", static_cast<int>(model::TransitionEasing::Out));
    easing_->addItem("Slow at both ends", static_cast<int>(model::TransitionEasing::InOut));
    easing_->setToolTip("How the blend is paced. Eases the sound with the picture");
    form->addRow("Pacing", easing_);

    // In seconds rather than frames, because it is a length of time somebody
    // has an opinion about -- "half a second" -- and the sequence's rate is
    // what turns that into frames. The floor is one frame's worth at any rate
    // anybody works at; below that there is no span left to blend across.
    duration_ = makeSpin(0.02, 60.0, 0.1, 2, " s");
    duration_->setObjectName("transition-duration");
    duration_->setToolTip("How long the blend lasts");
    form->addRow("Duration", duration_);

    // Where the span sits against the cut. The model already allows an
    // asymmetric one -- a dissolve that starts on the cut and runs into the
    // incoming clip is an ordinary thing to ask for -- and dragging an edge is
    // how it was reachable. This is the same three answers, named.
    alignment_ = new QComboBox(panel);
    alignment_->setObjectName("transition-alignment");
    alignment_->addItem("Centred on the cut", 0);
    alignment_->addItem("Starts at the cut", 1);
    alignment_->addItem("Ends at the cut", 2);
    form->addRow("Alignment", alignment_);

    remove_ = new QPushButton("Remove", panel);
    remove_->setObjectName("transition-remove");
    remove_->setToolTip("Take the blend off this cut, leaving both clips where they are");
    form->addRow(remove_);
    group_ = box;

    for (QComboBox* combo : {kind_, direction_, easing_}) {
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { pushSettings(); });
    }
    connect(softness_, &QDoubleSpinBox::valueChanged, this, [this] { pushSettings(); });
    connect(duration_, &QDoubleSpinBox::valueChanged, this, [this] { pushRange(); });
    connect(alignment_, &QComboBox::currentIndexChanged, this, [this] { pushRange(); });
    connect(remove_, &QPushButton::clicked, this, [this] { emit removeRequested(); });
}

void TransitionPage::bind(const ui::SequenceBinding& binding) {
    project_ = binding.project;
    sequenceId_ = binding.sequence;
    commands_ = binding.commands;
}

const model::Transition* TransitionPage::selected() const {
    if (project_ == nullptr || !transition_.isValid()) {
        return nullptr;
    }
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    const model::Track* track = sequence == nullptr ? nullptr : sequence->findTrack(track_);
    return track == nullptr ? nullptr : track->findTransition(transition_);
}

std::optional<time::RationalTime> TransitionPage::cut() const {
    const model::Transition* transition = selected();
    if (transition == nullptr || !transition->isCrossFade()) {
        return std::nullopt;
    }
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    const model::Track* track = sequence == nullptr ? nullptr : sequence->findTrack(track_);
    if (track == nullptr) {
        return std::nullopt;
    }
    // The outgoing clip's out point. The two clips a span joins are adjacent
    // and do not overlap -- that is the invariant the whole design rests on --
    // so this is also the incoming clip's in point, and asking either gives
    // the same answer.
    const model::Clip* outgoing = track->find(transition->from);
    return outgoing == nullptr ? std::optional<time::RationalTime>{} : outgoing->endExclusive();
}

void TransitionPage::fill(const model::Transition& transition) {
    group_->setEnabled(true);

    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    const auto rate = sequence->frameRate();

    filling_ = true;
    kind_->setCurrentIndex(kind_->findData(static_cast<int>(transition.kind)));
    direction_->setCurrentIndex(direction_->findData(static_cast<int>(transition.direction)));
    softness_->setValue(transition.softness);
    easing_->setCurrentIndex(easing_->findData(static_cast<int>(transition.easing)));
    duration_->setValue(transition.range.duration().toSecondsDouble());

    // Which of the three the span already is. Worked out rather than
    // remembered: the edges can be dragged, so the panel is not the only thing
    // that decides where a span sits, and a control showing the last thing
    // *it* was set to would contradict the timeline.
    int alignment = 0;
    if (const auto at = cut()) {
        const time::RationalTime cutAt = at->rescaledTo(rate);
        const time::TimeRange span = transition.range.rescaledTo(rate);
        if (span.start() == cutAt) {
            alignment = 1;
        } else if (span.endExclusive() == cutAt) {
            alignment = 2;
        } else if (span.start() != cutAt - time::RationalTime{span.duration().frames() / 2, rate}) {
            // Dragged to somewhere none of the three names, which the edges
            // allow and this panel should not misreport. Left blank rather
            // than shown as centred: an empty box reads as "none of these",
            // and picking one still sets it.
            alignment = -1;
        }
    }
    alignment_->setCurrentIndex(alignment < 0 ? -1 : alignment_->findData(alignment));
    filling_ = false;
}

void TransitionPage::showRowsFor(const model::Transition& transition) {
    // A dissolve has nowhere to travel, so it has no direction to choose. A
    // fade lies inside its clip and straddles no cut, so it has no alignment
    // to choose either -- rows go rather than grey out, because a control for
    // a question this kind does not ask says less than no control at all.
    //
    // Which kinds those are is the model's answer, not a second list kept
    // here: a kind that travels in the shape but not in this panel is a
    // transition nobody can aim.
    form_->setRowVisible(direction_, model::transitionTravels(transition.kind));
    form_->setRowVisible(softness_, model::transitionHasEdge(transition.kind));
    form_->setRowVisible(alignment_, transition.isCrossFade());
}

QString TransitionPage::kindName(model::TransitionKind kind) const {
    return kind_->itemText(kind_->findData(static_cast<int>(kind)));
}

void TransitionPage::resetToPlain() {
    filling_ = true;
    const edit::TransitionSettings plain;
    kind_->setCurrentIndex(kind_->findData(static_cast<int>(plain.kind)));
    direction_->setCurrentIndex(direction_->findData(static_cast<int>(plain.direction)));
    softness_->setValue(plain.softness);
    easing_->setCurrentIndex(easing_->findData(static_cast<int>(plain.easing)));
    filling_ = false;
    pushSettings();
}

void TransitionPage::pushSettings() {
    if (filling_ || commands_ == nullptr || project_ == nullptr || !transition_.isValid()) {
        return;
    }
    edit::TransitionSettings wanted;
    wanted.kind = static_cast<model::TransitionKind>(kind_->currentData().toInt());
    wanted.direction = static_cast<model::TransitionDirection>(direction_->currentData().toInt());
    wanted.softness = softness_->value();
    wanted.easing = static_cast<model::TransitionEasing>(easing_->currentData().toInt());
    auto built =
        edit::makeSetTransitionSettings(*project_, {sequenceId_, track_}, transition_, wanted);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit settingsEdited();
}

std::optional<time::TimeRange> TransitionPage::wantedRange() const {
    const model::Transition* transition = selected();
    const model::Sequence* sequence =
        project_ == nullptr ? nullptr : project_->findSequence(sequenceId_);
    if (transition == nullptr || sequence == nullptr) {
        return std::nullopt;
    }
    const auto rate = sequence->frameRate();
    // Rounded to whole frames, because that is what a span is made of. A
    // duration of "0.33 s" at 24fps is eight frames, and carrying the
    // remainder would make the same typed number mean different things on
    // different sequences.
    const auto frames =
        static_cast<std::int64_t>(std::llround(duration_->value() * rate.toDouble()));
    if (frames <= 0) {
        return std::nullopt;
    }
    const time::RationalTime span{frames, rate};

    // A fade lies inside its clip and is pinned to the end it fades at, so its
    // length has only one way to grow: away from that end. There is no
    // alignment to choose, and the control that offers one is hidden.
    if (!transition->isCrossFade()) {
        const time::TimeRange was = transition->range.rescaledTo(rate);
        return transition->isFadeOut() ? time::TimeRange{was.endExclusive() - span, span}
                                       : time::TimeRange{was.start(), span};
    }

    const auto at = cut();
    if (!at) {
        return std::nullopt;
    }
    const time::RationalTime cutAt = at->rescaledTo(rate);
    switch (alignment_->currentData().toInt()) {
        case 1:
            return time::TimeRange{cutAt, span};
        case 2:
            return time::TimeRange{cutAt - span, span};
        default:
            // Centred, and centred the way `makeAddCrossDissolve` centres one:
            // half the length before the cut, rounded down, so an odd frame
            // falls on the incoming side. Rounding the other way here would be
            // a second answer to where a centred span sits, and the two would
            // disagree by a frame every time somebody typed an odd duration.
            return time::TimeRange{cutAt - time::RationalTime{frames / 2, rate}, span};
    }
}

void TransitionPage::pushRange() {
    if (filling_ || commands_ == nullptr || project_ == nullptr || !transition_.isValid()) {
        return;
    }
    const auto wanted = wantedRange();
    const model::Transition* transition = selected();
    if (!wanted || transition == nullptr || *wanted == transition->range) {
        return;
    }
    auto built =
        edit::makeSetTransitionRange(*project_, {sequenceId_, track_}, transition_, *wanted);
    if (!built) {
        // Refused: there is not enough material either side of the cut to
        // reach into for a span that long. The panel puts the controls back to
        // what the transition actually is, rather than leaving a number on
        // screen that nothing acted on -- a spin box that keeps a value the
        // model rejected is the silent partial edit this panel exists to avoid.
        emit rangeRefused();
        return;
    }
    commands_->execute(*project_, std::move(*built));
    commands_->breakMerge();
    emit rangeEdited();
}

}  // namespace zaro::app::inspector
