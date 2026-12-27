#include "inspector/ClipTarget.h"

#include "zaro/core/model/Project.h"

namespace zaro::app::inspector {

void ClipTarget::bind(const ui::SequenceBinding& binding) {
    project_ = binding.project;
    sequenceId_ = binding.sequence;
    commands_ = binding.commands;
}

std::optional<time::RationalTime> ClipTarget::keyframeTime() const {
    return inspector::keyframeTime(selectedClip(), position_);
}

void ClipTarget::applyToSelection(const ClipEditBuilder& build) {
    if (commands_ == nullptr || project_ == nullptr || !clip_.isValid()) {
        return;
    }
    applyToEach(*project_, *commands_, {track_, clip_}, others_, build);
}

const model::Clip* ClipTarget::selectedClip() const {
    return clipAt(track_, clip_);
}

const model::Clip* ClipTarget::clipAt(model::TrackId track, model::ClipId clip) const {
    if (project_ == nullptr || !clip.isValid()) {
        return nullptr;
    }
    const model::Sequence* sequence = project_->findSequence(sequenceId_);
    if (sequence == nullptr) {
        return nullptr;
    }
    const model::Track* found = sequence->findTrack(track);
    return found != nullptr ? found->find(clip) : nullptr;
}

}  // namespace zaro::app::inspector
