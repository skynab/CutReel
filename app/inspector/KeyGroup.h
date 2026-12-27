// The keyer: what of this clip is transparent.
//
// Its own group rather than a corner of the secondary, because it looks like a
// qualifier and answers a different question -- one is "which pixels to
// correct", the other is "which pixels are there at all".
#pragma once

#include "inspector/ClipGroup.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;

namespace zaro::app::inspector {

class KeyGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit KeyGroup(QWidget* panel);

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    void push();

    QComboBox* kind_{nullptr};
    QDoubleSpinBox* red_{nullptr};
    QDoubleSpinBox* green_{nullptr};
    QDoubleSpinBox* blue_{nullptr};
    QDoubleSpinBox* tolerance_{nullptr};
    QDoubleSpinBox* softness_{nullptr};
    QDoubleSpinBox* spill_{nullptr};
    QDoubleSpinBox* lumaLow_{nullptr};
    QDoubleSpinBox* lumaHigh_{nullptr};
    QCheckBox* showMatte_{nullptr};
};

}  // namespace zaro::app::inspector
