#include "inspector/ClipGroup.h"

#include "zaro/core/model/Project.h"

namespace zaro::app::inspector {

void ClipGroup::bind(const ui::SequenceBinding& binding) {
    project_ = binding.project;
    sequenceId_ = binding.sequence;
    commands_ = binding.commands;
}

void ClipGroup::clear() {
    filling_ = true;
    clearControls();
    filling_ = false;
}

void ClipGroup::fill(const model::Clip& clip) {
    filling_ = true;
    fillControls(clip);
    filling_ = false;
}

std::optional<time::RationalTime> ClipGroup::keyframeTime() const {
    return inspector::keyframeTime(selectedClip(), position_);
}

void ClipGroup::applyToSelection(const ClipEditBuilder& build) {
    if (commands_ == nullptr || project_ == nullptr || !clip_.isValid()) {
        return;
    }
    applyToEach(*project_, *commands_, {track_, clip_}, others_, build);
}

const model::Clip* ClipGroup::selectedClip() const {
    if (project_ == nullptr || !clip_.isValid()) {
        return nullptr;
    }
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    if (sequence == nullptr) {
        return nullptr;
    }
    const model::Track* track = sequence->findTrack(track_);
    return track != nullptr ? track->find(clip_) : nullptr;
}

}  // namespace zaro::app::inspector
