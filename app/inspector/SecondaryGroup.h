// The secondary: a correction made only to the part of the picture a
// qualifier selects.
//
// Its correction is deliberately a subset of the primary's: temperature,
// exposure and saturation are what a keyed correction is almost always for, and
// every extra control here is one more thing between someone and the qualifier
// they are actually trying to set.
#pragma once

#include "inspector/ClipGroup.h"

class QCheckBox;
class QDoubleSpinBox;

namespace zaro::model {
struct Secondary;
}

namespace zaro::app {
class HueBand;
}

namespace zaro::app::inspector {

class SecondaryGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit SecondaryGroup(QWidget* panel);

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    /// The secondary as the controls currently describe it.
    [[nodiscard]] model::Secondary fromControls() const;
    void push();

    QCheckBox* qualifierOn_{nullptr};
    QCheckBox* showMask_{nullptr};
    HueBand* hueBand_{nullptr};
    QDoubleSpinBox* hueCentre_{nullptr};
    QDoubleSpinBox* hueWidth_{nullptr};
    QDoubleSpinBox* hueSoftness_{nullptr};
    QDoubleSpinBox* satLow_{nullptr};
    QDoubleSpinBox* satHigh_{nullptr};
    QDoubleSpinBox* lumaLow_{nullptr};
    QDoubleSpinBox* lumaHigh_{nullptr};
    QDoubleSpinBox* temperature_{nullptr};
    QDoubleSpinBox* exposure_{nullptr};
    QDoubleSpinBox* saturation_{nullptr};
};

}  // namespace zaro::app::inspector
