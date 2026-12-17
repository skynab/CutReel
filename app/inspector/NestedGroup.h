// The one control a nested clip has that no other kind does: a way in.
#pragma once

#include "inspector/ClipGroup.h"

class QLabel;
class QPushButton;

namespace zaro::app::inspector {

class NestedGroup : public ClipGroup {
    Q_OBJECT

public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit NestedGroup(QWidget* panel);

signals:
    /// Show the sequence the selected clip is made of. See
    /// `EffectControls::openSequenceRequested`.
    void openRequested(model::SequenceId sequence);

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;

    QLabel* name_{nullptr};
    QPushButton* open_{nullptr};
};

}  // namespace zaro::app::inspector
