// A mask: where on the screen this clip shows through.
//
// A shape with a size, a centre, a corner and a feather, or a path somebody
// drew on the picture. The pen and the tracker are not this group's: the
// overlay that draws on the picture and the frames a tracker reads both belong
// to the window, so those two buttons ask rather than act.
#pragma once

#include "inspector/ClipGroup.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QPushButton;

namespace zaro::app::inspector {

class MaskGroup : public ClipGroup {
    Q_OBJECT

public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit MaskGroup(QWidget* panel);

    /// Show whether the pen is out. See `EffectControls::setDrawingMask`.
    void setDrawing(bool drawing);

signals:
    /// The pen was turned on or off.
    void drawRequested(bool drawing);
    /// Follow the mask through the rest of the clip.
    void trackRequested();

private:
    void fillControls(const model::Clip& clip) override;
    void push();
    /// Turn the shape into the path that draws it.
    ///
    /// One click, and the picture does not change: the converted path covers
    /// the same pixels the rectangle or ellipse did, which is what makes it
    /// safe to offer without a warning. What changes is that the outline now
    /// has points on it somebody can drag.
    void convertToPath();

    QComboBox* shape_{nullptr};
    QDoubleSpinBox* width_{nullptr};
    QDoubleSpinBox* height_{nullptr};
    QDoubleSpinBox* x_{nullptr};
    QDoubleSpinBox* y_{nullptr};
    QDoubleSpinBox* corner_{nullptr};
    QDoubleSpinBox* feather_{nullptr};
    QCheckBox* inverted_{nullptr};
    QPushButton* toPath_{nullptr};
    QPushButton* draw_{nullptr};
    QPushButton* follow_{nullptr};
};

}  // namespace zaro::app::inspector
