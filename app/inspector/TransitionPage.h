// The inspector's transition page: what a cut blends like.
//
// The third thing a selection can be. A transition holds a kind, a direction, a
// softness, a pacing and a length, and none of the transform, grade, mask or
// level a clip has -- so, like the track page, it shared nothing with a clip's
// page but the panel's header and its `updating_` flag. Out of EffectControls
// for that reason.
//
// **It fills and writes; the panel decides when it is shown.** What it writes is
// reported as one of three signals, because each asks the panel for something
// different: new settings can change which rows the page shows, a new length
// only changes the header, and a length the model refused means the controls
// have to be read back.
#pragma once

#include <QObject>
#include <QString>
#include <optional>

#include "zaro/core/model/Ids.h"
#include "zaro/core/model/Transition.h"
#include "zaro/core/time/TimeRange.h"
#include "zaro/ui/SequenceBinding.h"

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QPushButton;
class QWidget;

namespace zaro::app::inspector {

class TransitionPage : public QObject {
    Q_OBJECT

public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are, and the panel places the group in its column.
    explicit TransitionPage(QWidget* panel);

    void bind(const ui::SequenceBinding& binding);

    /// Which transition the page is about, and the track it is on. An invalid
    /// transition for none.
    void select(model::TrackId track, model::TransitionId transition) {
        track_ = track;
        transition_ = transition;
    }
    [[nodiscard]] bool hasSelection() const { return transition_.isValid(); }
    /// The selected transition, or null when there is none or it has gone.
    [[nodiscard]] const model::Transition* selected() const;

    [[nodiscard]] QWidget* group() const { return group_; }

    /// Read `transition` into the controls, without writing any of it back.
    void fill(const model::Transition& transition);

    /// Show only the rows `transition`'s kind asks a question with.
    void showRowsFor(const model::Transition& transition);

    /// What the kind picker calls `kind`. The header reads it from here rather
    /// than keeping a second table of display names that could drift.
    [[nodiscard]] QString kindName(model::TransitionKind kind) const;

    /// Back to a plain cross dissolve, leaving the length alone. One write,
    /// reported as `settingsEdited`.
    void resetToPlain();

signals:
    /// Kind, direction, softness or pacing was written. Which rows show may
    /// have changed with it, and the header names the kind.
    void settingsEdited();
    /// Duration or alignment was written. The header carries the length.
    void rangeEdited();
    /// The model refused a length -- there is not enough material either side
    /// of the cut -- so the controls are showing something nothing acted on.
    void rangeRefused();
    /// Remove was pressed. See `EffectControls::removeTransitionRequested`.
    void removeRequested();

private:
    /// Where the cut a two-sided span straddles falls. Nothing for a fade,
    /// which lies inside its clip and straddles no cut at all.
    [[nodiscard]] std::optional<time::RationalTime> cut() const;
    /// The range the duration and alignment controls currently describe, or
    /// nothing when they describe what the transition already is.
    ///
    /// Separate from pushing it so the two controls can share one answer: a
    /// duration change on a fade keeps the pinned end, a duration change on a
    /// cross fade keeps the alignment, and an alignment change keeps the
    /// length. One function, three questions, rather than three functions that
    /// each have to know where the cut is.
    [[nodiscard]] std::optional<time::TimeRange> wantedRange() const;
    /// Kind, direction, softness and easing are one write: they are one
    /// question -- what does this cut do -- and `edit::TransitionSettings`
    /// carries all four, so choosing a wipe and then softening its edge is one
    /// thing to undo rather than two.
    void pushSettings();
    /// Duration and alignment are the other. Both are the span's range, and
    /// which one moved decides which end stays put -- see `wantedRange`.
    void pushRange();

    model::Project* project_{nullptr};
    model::SequenceId sequenceId_;
    edit::CommandStack* commands_{nullptr};
    model::TrackId track_;
    model::TransitionId transition_;
    /// True while `fill` or `resetToPlain` is writing into the controls, so
    /// their change signals do not bounce straight back into the model.
    bool filling_{false};

    QWidget* group_{nullptr};
    QFormLayout* form_{nullptr};
    QComboBox* kind_{nullptr};
    QComboBox* direction_{nullptr};
    QDoubleSpinBox* softness_{nullptr};
    QComboBox* easing_{nullptr};
    QDoubleSpinBox* duration_{nullptr};
    QComboBox* alignment_{nullptr};
    QPushButton* remove_{nullptr};
};

}  // namespace zaro::app::inspector
