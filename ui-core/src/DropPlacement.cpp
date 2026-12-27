#include "zaro/ui/DropPlacement.h"

#include "zaro/core/time/TimeRange.h"

namespace zaro::ui {
namespace {

/// Which track of its kind a clip over `range` would land on: the one asked
/// for, or a new one when that is taken or locked.
DropSpot::Landing landingFor(const model::Sequence& sequence, model::TrackKind kind,
                             model::TrackId wanted, const time::TimeRange& range) {
    DropSpot::Landing landing;
    landing.kind = kind;
    const model::Track* track = wanted.isValid() ? sequence.findTrack(wanted) : nullptr;
    // A locked track refuses an edit as firmly as an occupied one, and means
    // the same thing here: not this row, then.
    landing.newTrack = track == nullptr || track->isLocked() || !track->clipsIn(range).empty();
    landing.track = landing.newTrack ? model::TrackId{} : wanted;
    return landing;
}

}  // namespace

DropSpot dropSpotAt(const model::Sequence& sequence, const TimelineLayout& layout,
                    const DropItem& item, std::int32_t y, const time::RationalTime& start,
                    const time::RationalTime& duration) {
    const auto& metrics = layout.metrics();
    DropSpot spot;
    spot.duration = duration;
    spot.start = start.frames() < 0 ? time::RationalTime{0, sequence.frameRate()} : start;
    const time::TimeRange range{spot.start, spot.duration};

    // Where the block of picture rows ends and the block of sound rows begins,
    // which is the line that decides what a drop between rows -- or past the
    // last one -- means.
    const std::int32_t audioTop = layout.soundBlockTop(sequence);

    const auto row = layout.rowAt(sequence, y);
    spot.at.kind =
        row ? row->kind : (y < audioTop ? model::TrackKind::Video : model::TrackKind::Audio);
    // Sound has nowhere to be on a picture row: a file with no picture in it
    // would draw as a blank block and show nothing. A take with picture in it
    // may be aimed at either block, and brings both halves either way; where
    // the pointer is decides which half lands under it.
    //
    // A title, and a file with picture but no sound, are the mirror of the
    // first case: picture and nothing else, so a sound row is not somewhere
    // they can go, whatever they were aimed at. Letting one land there made a
    // silent sound clip on that row and the picture on V1, linked to it.
    if (item.title) {
        spot.at.kind = model::TrackKind::Video;
    } else if (!item.picture) {
        spot.at.kind = model::TrackKind::Audio;
    } else if (!item.sound) {
        spot.at.kind = model::TrackKind::Video;
    }

    // A band along the outer edge of the rows asks for a row of its own.
    //
    // Above the top picture row, and below the bottom sound row, there is
    // nothing else the gesture could mean -- and it is the only way to ask for
    // a new row at all when the one already there has room for the clip. The
    // band is at the top of the block rather than above it because there is no
    // "above": the ruler is there, and the rows start directly under it.
    bool wantsNewRow = false;
    if (y < metrics.rulerHeight + kNewRowBand && (item.title || item.picture)) {
        // Named as picture even where there are no picture rows yet, which is
        // the one case where the top of the block and the top of the sound
        // block are the same pixel.
        spot.at.kind = model::TrackKind::Video;
        wantsNewRow = true;
    } else if (spot.at.kind == model::TrackKind::Audio && !row) {
        wantsNewRow = true;  // past the last sound row, over nothing at all
    }

    // Otherwise the row under the pointer, unless the redirection above moved
    // the drop to the other block, in which case the first row of that block is
    // what it was nearest to.
    const auto& tracks =
        spot.at.kind == model::TrackKind::Video ? sequence.videoTracks() : sequence.audioTracks();
    model::TrackId wanted;
    if (wantsNewRow) {
        wanted = model::TrackId{};
    } else if (row && row->kind == spot.at.kind) {
        wanted = row->track;
    } else if (!tracks.empty()) {
        wanted = tracks.front().id();
    }
    spot.at = landingFor(sequence, spot.at.kind, wanted, range);

    // The other half of the take, on the first row of the other block -- A1 or
    // V1 if it is free there, and a row of its own if it is not. Not a
    // property of where the pointer is: the pointer chose which half lands
    // under it, and a take that has picture and sound arrives whole either
    // way. Dropping a take on a sound row used to bring in its sound alone,
    // which meant the same file behaved as two different files depending on
    // which row it was let go of over.
    //
    // A title has no other half at all: it is picture and nothing else.
    const bool wantsSound = !item.title && spot.at.kind == model::TrackKind::Video && item.sound;
    const bool wantsPicture =
        !item.title && spot.at.kind == model::TrackKind::Audio && item.picture;
    if (wantsSound || wantsPicture) {
        const model::TrackKind kind =
            wantsSound ? model::TrackKind::Audio : model::TrackKind::Video;
        const auto& partnerTracks =
            kind == model::TrackKind::Video ? sequence.videoTracks() : sequence.audioTracks();
        spot.partner = landingFor(
            sequence, kind, partnerTracks.empty() ? model::TrackId{} : partnerTracks.front().id(),
            range);
    }
    return spot;
}

}  // namespace zaro::ui
