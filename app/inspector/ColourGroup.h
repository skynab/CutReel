// Colour: the primary correction, the curves, a look LUT, the three wheels and
// the vignette -- the grade a clip carries, in the order it is applied.
//
// Temperature, tint, exposure, contrast and saturation are animatable rows (see
// ParamRows.h); this group owns their fields and writes their static values, as
// one correction per selected clip. Everything under them is one clip's own
// work -- a curve somebody drew, a LUT they loaded, a set of wheels they
// balanced -- and writes to the primary only. For a multi-selection those rows
// are put away (`showClipOwnRows`), so the panel cannot write the primary's
// while the header names three clips.
//
// **Finished in two more steps, deliberately.** The wheels and the vignette
// belong in this group but were always made after the groups that follow it in
// the panel, and Qt orders tabbing by when a widget joins the window. So the
// panel calls `addWheels` and `addVignette` where it always made them, and the
// rows land in the same places in the same order.
#pragma once

#include <array>

#include "inspector/ClipGroup.h"

class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QPushButton;

namespace zaro::model {
struct ColorCurves;
struct LutRef;
struct ToneCurves;
}  // namespace zaro::model

namespace zaro::app {
class CurveEditor;
}

namespace zaro::app::inspector {

class ParamRows;

class ColourGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are, and the five correction rows are added to `rows`.
    ColourGroup(QWidget* panel, ParamRows& rows);
    /// The three wheels, after the groups the panel builds between.
    void addWheels();
    /// The vignette, after the wheels.
    void addVignette();

    /// Write the correction the fields show to every selected clip. A
    /// parameter that animates on a clip keeps its static value there.
    void pushColor();
    /// Show or hide the rows that are one clip's own work rather than a value
    /// several clips can share. See the file comment.
    void showClipOwnRows(bool visible);

    /// Where the grade chain's nodes land when clicked: the curves, and the
    /// LUT. See `EffectControls::revealStage`.
    [[nodiscard]] QWidget* curvesWidget() const;
    [[nodiscard]] QWidget* lutWidget() const;

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    void pushCurves(const model::ToneCurves& curves, bool committed);
    void pushColorCurves(const model::ColorCurves& curves, bool committed);
    void pushLut(const model::LutRef& lut);
    void pushWheels();
    void pushVignette();
    /// Write this clip's grade out as a .cube.
    ///
    /// What could not be carried is said before the file is written, not
    /// after: a look file that silently does not match the shot it came from
    /// is worse than no look file, and the moment to find out is while
    /// somebody is still deciding whether to write it.
    void saveLookAsCube();

    QWidget* panel_{nullptr};
    QFormLayout* form_{nullptr};
    QDoubleSpinBox* temperature_{nullptr};
    QDoubleSpinBox* tint_{nullptr};
    QDoubleSpinBox* exposure_{nullptr};
    QDoubleSpinBox* contrast_{nullptr};
    QDoubleSpinBox* saturation_{nullptr};
    CurveEditor* curves_{nullptr};
    QWidget* lutRow_{nullptr};
    QPushButton* lutLoad_{nullptr};
    QPushButton* lutClear_{nullptr};
    QPushButton* lutSave_{nullptr};
    QLabel* lutName_{nullptr};
    QDoubleSpinBox* lutAmount_{nullptr};
    /// Shadows, midtones and highlights: offset, power and slope per channel.
    QWidget* wheelsBox_{nullptr};
    std::array<QDoubleSpinBox*, 9> wheels_{};
    QDoubleSpinBox* vignetteAmount_{nullptr};
    QDoubleSpinBox* vignetteMidpoint_{nullptr};
    QDoubleSpinBox* vignetteFeather_{nullptr};
    QDoubleSpinBox* vignetteRoundness_{nullptr};
};

}  // namespace zaro::app::inspector
