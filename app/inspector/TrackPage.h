// The inspector's track page: what a track is, rather than what is on it.
//
// Its name, whether it plays, whether it can be edited, and -- for a sound
// track -- what it contributes to the mix. Out of EffectControls because none
// of it shares anything with a clip's page: not a row, not a writer, not the
// selection. A track selection is never valid at the same time as a clip
// selection, and the only things the two pages had in common were the panel's
// header and its `updating_` flag.
//
// **It fills and writes; the panel decides when it is shown.** Which tab is up,
// what the header says and whether the Audio tab is enabled are questions about
// the whole panel, so EffectControls still answers them, asking this page for
// its groups and its track.
#pragma once

#include <QObject>

#include "zaro/core/model/Ids.h"
#include "zaro/ui/SequenceBinding.h"

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QWidget;

namespace zaro::model {
class Track;
}

namespace zaro::app::inspector {

class TrackPage : public QObject {
    Q_OBJECT

public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are, and the panel places the two groups in its column.
    explicit TrackPage(QWidget* panel);

    void bind(const ui::SequenceBinding& binding);

    /// Which track the page is about. Invalid for none.
    void select(model::TrackId track) { track_ = track; }
    [[nodiscard]] bool hasSelection() const { return track_.isValid(); }
    /// The selected track, or null when there is none or it has gone.
    [[nodiscard]] const model::Track* selected() const;

    /// Name, kind and the switches, for the Inspector tab.
    [[nodiscard]] QWidget* inspectorGroup() const { return group_; }
    /// Level, balance and solo, for the Audio tab. A sound track's only.
    [[nodiscard]] QWidget* levelGroup() const { return levelGroup_; }

    /// Read `track` into the controls, without writing any of it back.
    void fill(const model::Track& track);

signals:
    /// Something about the track was written to the model.
    void edited();

private:
    void pushState();
    void pushLock();
    void pushName();

    model::Project* project_{nullptr};
    model::SequenceId sequenceId_;
    edit::CommandStack* commands_{nullptr};
    model::TrackId track_;
    /// True while `fill` is writing into the controls, so their change signals
    /// do not bounce straight back into the model.
    bool filling_{false};

    QWidget* group_{nullptr};
    QLineEdit* name_{nullptr};
    QLabel* kind_{nullptr};
    QCheckBox* muted_{nullptr};
    QCheckBox* locked_{nullptr};
    QCheckBox* syncLocked_{nullptr};
    QWidget* levelGroup_{nullptr};
    QDoubleSpinBox* gain_{nullptr};
    QDoubleSpinBox* pan_{nullptr};
    QCheckBox* soloed_{nullptr};
};

}  // namespace zaro::app::inspector
