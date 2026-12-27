// Where something dragged onto the timeline lands.
//
// The panel knows how long the thing is and where the pointer is in time; what
// that adds up to -- which row, whether a new one has to be made, and where the
// other half of a take goes -- is a question about the sequence and its rows,
// and is answered here, where it can be tested without a window or a drag.
#pragma once

#include <cstdint>
#include <optional>

#include "zaro/core/model/Ids.h"
#include "zaro/core/model/Sequence.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/ui/TimelineLayout.h"

namespace zaro::ui {

/// What a drop at a given point would do.
///
/// Worked out on every mouse-move so the panel can draw it, and worked out
/// again on the drop rather than trusted: conforming an empty sequence to the
/// first file changes the frame rate the start time is expressed in.
struct DropSpot {
    /// One clip's destination.
    struct Landing {
        model::TrackKind kind{model::TrackKind::Video};
        /// The track it joins. Invalid when a new one is wanted, which is what
        /// happens when the clip would land on top of something.
        model::TrackId track;
        bool newTrack{false};
    };
    /// Where the pointer put it: the half of the take somebody aimed at.
    Landing at;
    /// Where the other half of the take goes.
    ///
    /// A file with both streams arrives as two clips, linked -- the arrangement
    /// `cutreel-cut` writes and the one the mixer can hear, since the audio
    /// graph reads clips on audio tracks and nothing else. So a take dropped on
    /// a picture row puts its sound on a sound row, and a take dropped on a
    /// sound row puts its picture on a picture row: the pointer chooses where
    /// one half lands, not which halves come in. Empty only when the file has
    /// nothing to put on the other side.
    std::optional<Landing> partner;
    time::RationalTime start{};
    time::RationalTime duration{};
};

/// What is being dropped, as far as where it can go is concerned.
struct DropItem {
    /// Whether it has a picture to put on a picture row.
    bool picture{false};
    /// Whether it has sound to put on a sound row.
    bool sound{false};
    /// A title: picture the application makes itself, with no file behind it.
    /// It goes on a picture row whatever row it was aimed at, and it has no
    /// other half to bring.
    bool title{false};
};

/// How tall the band along the top of the rows is that asks for a new picture
/// row, in pixels below the ruler.
inline constexpr std::int32_t kNewRowBand = 12;

/// Where `item` lands when let go of at height `y`, as a clip `duration` long
/// starting at `start`.
///
/// `start` is where the clip begins, already decided by the caller -- snapped
/// to whatever the pointer was near, or flush against the clip before it in a
/// run placed end to end -- and is clamped to the start of the sequence.
/// Everything else is worked out against that start rather than against the
/// pointer: a row with something in the way, or a locked one, is not a row the
/// clip can join, and a row of its own is asked for instead.
[[nodiscard]] DropSpot dropSpotAt(const model::Sequence& sequence, const TimelineLayout& layout,
                                  const DropItem& item, std::int32_t y,
                                  const time::RationalTime& start,
                                  const time::RationalTime& duration);

}  // namespace zaro::ui
