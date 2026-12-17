#include "inspector/ClipEdits.h"

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/model/Project.h"

namespace zaro::app::inspector {

void applyToEach(model::Project& project, edit::CommandStack& commands,
                 const edit::ClipRef& primary, const std::vector<edit::ClipRef>& others,
                 const ClipEditBuilder& build) {
    edit::CommandStack::Group group{commands};
    auto run = [&](model::TrackId track, model::ClipId clip) {
        auto built = build(track, clip);
        if (built) {
            commands.execute(project, std::move(*built));
        }
    };
    run(primary.track, primary.clip);
    for (const edit::ClipRef& other : others) {
        run(other.track, other.clip);
    }
}

std::optional<time::RationalTime> keyframeTime(const model::Clip* clip,
                                               const time::RationalTime& position) {
    if (clip == nullptr || position.rate().isZero()) {
        return std::nullopt;
    }
    if (!clip->timelineRange.contains(position.rescaledTo(clip->start().rate()))) {
        return std::nullopt;
    }
    return clip->baseSourceTimeAt(position);
}

}  // namespace zaro::app::inspector
