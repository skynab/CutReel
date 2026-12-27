// The cameras of a multicam clip: which one is live, when to cut to another,
// and how far into each the group's zero point is.
//
// Switching an angle is a cut, which is why this cannot simply set a field: the
// clip is split and the part after takes the new angle. The sync offsets are not
// a cut and are the thing nothing else in the program can currently set at all.
#pragma once

#include "inspector/ClipGroup.h"

class QDoubleSpinBox;
class QListWidget;
class QPushButton;

namespace zaro::app::inspector {

class AnglesGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit AnglesGroup(QWidget* panel);

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    /// Fill the angle list from the clip, and put the offset field on whichever
    /// row is picked.
    void showAngles();
    void pushOffset();
    void switchToAngle();

    QListWidget* list_{nullptr};
    QDoubleSpinBox* offset_{nullptr};
    QPushButton* switch_{nullptr};
};

}  // namespace zaro::app::inspector
