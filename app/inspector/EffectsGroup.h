// The effect stack: a clip's blurs, sharpens and the rest, in order.
//
// A list, because order is what a list has: blurring and then sharpening is not
// the same picture as sharpening and then blurring. Under it, a fixed pool of
// parameter rows relabelled from `model::parametersOf`, so that adding an effect
// to the model is data rather than another widget here -- the claim only holds
// if the panel reads the same table the renderer does.
#pragma once

#include <array>
#include <vector>

#include "zaro/core/model/Effect.h"

#include "inspector/ClipGroup.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QToolButton;

namespace zaro::app::inspector {

class EffectsGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit EffectsGroup(QWidget* panel);

private:
    /// How many parameters one effect can show. Rows past an effect's own
    /// count are hidden.
    static constexpr int kMaxParams = 4;

    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    /// Rebuild the list and the parameter rows from the selected clip.
    void showStack();
    /// Write `stack` as the clip's whole effect stack. Whether it was taken.
    bool apply(const std::vector<model::Effect>& stack);
    /// Turn a curve on or off for one parameter row.
    ///
    /// Switching the stopwatch on seeds a keyframe at the playhead holding the
    /// value that is showing, so the picture does not move; switching it off
    /// keeps the value that is showing as the static one, so it does not move
    /// then either. The same bargain the clip's own parameters make.
    void toggleAnimated(int row, bool on);
    void toggleKeyframe(int row);
    void push();

    QListWidget* list_{nullptr};
    QComboBox* kind_{nullptr};
    QPushButton* add_{nullptr};
    QPushButton* remove_{nullptr};
    QPushButton* up_{nullptr};
    QPushButton* down_{nullptr};
    QCheckBox* enabled_{nullptr};
    std::array<QLabel*, kMaxParams> paramLabels_{};
    std::array<QDoubleSpinBox*, kMaxParams> paramSpins_{};
    std::array<QToolButton*, kMaxParams> paramStopwatches_{};
    std::array<QToolButton*, kMaxParams> paramKeyframes_{};
    /// Which parameter each row is showing at the moment. The rows are a pool
    /// that gets relabelled, so a handler cannot capture its parameter the way
    /// the panel's fixed rows do.
    std::array<model::EffectParam, kMaxParams> paramOf_{};
};

}  // namespace zaro::app::inspector
