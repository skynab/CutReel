// A generated picture's box and fill, and how its animation is pinned.
//
// Shown for a clip that is one -- shape or title, since a title has a box and a
// colour and they are the same fields. The controls are meaningless on a clip
// with media, and a panel full of inert fields is worse than one that says
// nothing.
//
// A title's words and typeface are TextGroup's. Both groups write the same
// `model::Graphic`, so each starts from what the clip already says and changes
// only its own fields -- an edit in one must never drop what the other set.
#pragma once

#include "inspector/ClipGroup.h"

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;

namespace zaro::app::inspector {

class GraphicGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit GraphicGroup(QWidget* panel);

    /// A shape, or the box a title sits in. A title shares the box and the fill
    /// with a shape and has neither a kind to pick nor corners to round, so
    /// those rows go and the heading says which of the two this is.
    void showAsShape(bool shape);

private:
    void fillControls(const model::Clip& clip) override;
    void push();
    /// The stretches at either end that keep their timing when the clip is
    /// trimmed -- see `edit::makeSetResponsive`.
    void pushResponsive();

    QFormLayout* form_{nullptr};
    QComboBox* kind_{nullptr};
    QDoubleSpinBox* width_{nullptr};
    QDoubleSpinBox* height_{nullptr};
    QDoubleSpinBox* corner_{nullptr};
    QDoubleSpinBox* feather_{nullptr};
    QDoubleSpinBox* red_{nullptr};
    QDoubleSpinBox* green_{nullptr};
    QDoubleSpinBox* blue_{nullptr};
    /// How transparent the fill is. Coverage rather than brightness: a shape
    /// at 0.5 is a half-transparent shape, not a darker one. Distinct from the
    /// clip's own opacity, which fades the shape *and* anything the graphic
    /// draws inside it.
    QDoubleSpinBox* alpha_{nullptr};
    QDoubleSpinBox* intro_{nullptr};
    QDoubleSpinBox* outro_{nullptr};
};

}  // namespace zaro::app::inspector
