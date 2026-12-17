#include "zaro/ui/ClipDrag.h"

#include <algorithm>
#include <map>

#include "zaro/core/time/TimeRange.h"

namespace zaro::ui {
namespace {

const model::Clip* findClip(const model::Sequence& sequence, const edit::ClipRef& ref) {
    const model::Track* track = sequence.findTrack(ref.track);
    return track != nullptr ? track->find(ref.clip) : nullptr;
}

bool sameClip(const edit::ClipRef& a, const edit::ClipRef& b) noexcept {
    return a.track == b.track && a.clip == b.clip;
}

}  // namespace

std::optional<MoveTarget> moveTargetAt(const model::Sequence& sequence,
                                       const TimelineLayout& layout, const edit::ClipRef& dragged,
                                       bool wholeSet, std::int32_t y,
                                       const time::RationalTime& start) {
    const model::Track* from = sequence.findTrack(dragged.track);
    const model::Clip* clip = from != nullptr ? from->find(dragged.clip) : nullptr;
    if (clip == nullptr) {
        return std::nullopt;
    }

    MoveTarget target;
    target.start = start.frames() < 0 ? time::RationalTime{0, sequence.frameRate()} : start;
    target.delta = target.start - clip->start();
    target.track = dragged.track;
    if (wholeSet) {
        return target;
    }
    if (const auto row = layout.rowAt(sequence, y); row && row->track != dragged.track) {
        const model::Track* wanted = sequence.findTrack(row->track);
        if (wanted != nullptr && wanted->kind() == from->kind() && !wanted->isLocked()) {
            target.track = row->track;
        }
    }
    return target;
}

bool moves(const edit::ClipRef& dragged, const MoveTarget& target) noexcept {
    return target.track != dragged.track || target.delta.frames() != 0;
}

Result<edit::CommandPtr> moveEdit(model::Project& project, model::SequenceId sequence,
                                  const std::vector<edit::ClipRef>& selection,
                                  const edit::ClipRef& dragged, const MoveTarget& target) {
    const model::Sequence* seq = project.findSequence(sequence);
    if (seq == nullptr || findClip(*seq, dragged) == nullptr) {
        return Error{ErrorCode::NotFound, "the clip being dragged is not in the sequence"};
    }
    if (!moves(dragged, target)) {
        return Error{ErrorCode::InvalidData, "the clip would not move"};
    }
    if (selection.size() > 1) {
        return edit::makeMoveClips(project, sequence, selection, target.delta);
    }
    return edit::makeMove(project, {sequence, dragged.track}, dragged.clip, target.track,
                          target.start);
}

std::vector<edit::ClipRef> withLinkedPartners(const model::Sequence& sequence,
                                              const std::vector<edit::ClipRef>& selection) {
    std::vector<edit::ClipRef> all;
    const auto alreadyThere = [&all](const edit::ClipRef& ref) {
        return std::any_of(all.begin(), all.end(),
                           [&ref](const edit::ClipRef& had) { return sameClip(had, ref); });
    };

    for (const edit::ClipRef& picked : selection) {
        const model::Clip* clip = findClip(sequence, picked);
        if (clip == nullptr) {
            continue;
        }
        if (!alreadyThere(picked)) {
            all.push_back(picked);
        }
        if (!clip->link.isValid()) {
            continue;
        }
        // Its link group, across every track.
        for (const auto* tracks : {&sequence.videoTracks(), &sequence.audioTracks()}) {
            for (const model::Track& track : *tracks) {
                if (track.isLocked()) {
                    continue;
                }
                for (const model::Clip& candidate : track.clips()) {
                    const edit::ClipRef ref{track.id(), candidate.id};
                    if (candidate.link == clip->link && !alreadyThere(ref)) {
                        all.push_back(ref);
                    }
                }
            }
        }
    }
    return all;
}

std::vector<edit::PastedClip> duplicatesAt(model::Project& project, model::SequenceId sequence,
                                           const std::vector<edit::ClipRef>& clips,
                                           const edit::ClipRef& dragged, const MoveTarget& target) {
    std::vector<edit::PastedClip> placing;
    const model::Sequence* seq = project.findSequence(sequence);
    if (seq == nullptr || findClip(*seq, dragged) == nullptr || !moves(dragged, target)) {
        return placing;
    }

    std::map<std::uint64_t, model::LinkId> relinked;
    for (const edit::ClipRef& ref : clips) {
        const model::Clip* clip = findClip(*seq, ref);
        if (clip == nullptr) {
            continue;
        }
        const time::RationalTime at = clip->start() + target.delta;
        if (at.frames() < 0) {
            continue;
        }
        model::Clip fresh = *clip;
        fresh.id = project.ids().next<model::ClipTag>();
        if (clip->link.isValid()) {
            auto found = relinked.find(clip->link.value());
            if (found == relinked.end()) {
                found = relinked.emplace(clip->link.value(), project.ids().next<model::LinkTag>())
                            .first;
            }
            fresh.link = found->second;
        }
        fresh.timelineRange = time::TimeRange{at, clip->duration()};
        const model::TrackId landing = sameClip(ref, dragged) ? target.track : ref.track;
        placing.push_back(edit::PastedClip{landing, std::move(fresh)});
    }
    return placing;
}

std::optional<time::RationalTime> edgeAt(const model::Sequence& sequence, const edit::ClipRef& clip,
                                         edit::Edge edge) {
    const model::Clip* found = findClip(sequence, clip);
    if (found == nullptr) {
        return std::nullopt;
    }
    return edge == edit::Edge::In ? found->start() : found->endExclusive();
}

Result<edit::CommandPtr> trimEdit(model::Project& project, model::SequenceId sequence,
                                  const std::vector<edit::ClipRef>& selection,
                                  const edit::ClipRef& dragged, edit::Edge edge,
                                  const time::RationalTime& delta, bool ripple) {
    if (selection.size() > 1 && !ripple) {
        return edit::makeTrimClips(project, sequence, selection, edge, delta);
    }
    const edit::EditTarget target{sequence, dragged.track};
    return ripple ? edit::makeRippleTrim(project, target, dragged.clip, edge, delta)
                  : edit::makeTrim(project, target, dragged.clip, edge, delta);
}

}  // namespace zaro::ui
