// Filtering and compression for the selected clips: the repair a track's
// channel strip cannot do, because a track's applies to everything on it.
//
// "Repair" rather than "EQ and compression", because that is what these are for
// on a clip. The mix decision -- everything on this track gets the same high
// pass -- belongs to the track, and has a channel strip of its own in the mixer.
//
// The one group on the Audio page that is a value rather than a piece of work,
// so it stays up for a multi-selection and writes to every selected clip.
#pragma once

#include "inspector/ClipGroup.h"

class QCheckBox;
class QDoubleSpinBox;

namespace zaro::app::inspector {

class ProcessingGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are.
    explicit ProcessingGroup(QWidget* panel);

private:
    void clearControls() override;
    void fillControls(const model::Clip& clip) override;
    /// Two switches and their settings, written as one command -- see
    /// `edit::makeSetClipProcessing`.
    void push();

    QCheckBox* eqOn_{nullptr};
    QDoubleSpinBox* highPass_{nullptr};
    QDoubleSpinBox* lowPass_{nullptr};
    QDoubleSpinBox* peakHz_{nullptr};
    QDoubleSpinBox* peakGain_{nullptr};
    QDoubleSpinBox* peakQ_{nullptr};
    QCheckBox* compressorOn_{nullptr};
    QDoubleSpinBox* threshold_{nullptr};
    QDoubleSpinBox* ratio_{nullptr};
    QDoubleSpinBox* attack_{nullptr};
    QDoubleSpinBox* release_{nullptr};
    QDoubleSpinBox* makeup_{nullptr};
};

}  // namespace zaro::app::inspector
