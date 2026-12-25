#pragma once

#include <cstddef>
#include <cstdint>

#include "zaro/core/model/Ids.h"

namespace zaro::media {
struct MediaInfo;
}

namespace zaro::model {

class Project;

/// How a file's picture is drawn now, against how it was drawn when clips were
/// set up on it: its stored width stretched by `stretch`, then turned a further
/// `turn` degrees clockwise -- the order a file's pixel aspect and its display
/// matrix apply in. Turns are quarter turns; see media::quarterTurn.
struct PictureChange {
    std::int32_t turn{0};
    double stretch{1.0};
};

/// Keep every clip of `media` on the picture it was set up against, now that
/// the picture is drawn differently.
///
/// Builds before this one drew a file's stored pixels as they were: an
/// anamorphic picture squeezed, a phone's portrait clip on its side. Opened
/// now, the same files are drawn the shape they are and the right way up, so
/// what a clip says about its source is said about a different picture.
///
/// - **What is about the picture follows it.** The anchor is a point in the
///   picture, so it moves with the point it was on; a crop cuts an edge of the
///   picture, so it moves to wherever that edge is now; a scale stretches the
///   picture along its own sides, so it swaps with them when they swap. A clip
///   that was left as it was is then the same framing, stood up.
/// - **A clip turned by hand to stand its picture up gives that turn back.**
///   Turning a portrait clip by hand was the only way to have it upright
///   before, and that turn on top of the file's own would lay it on its side
///   again. A clip whose own rotation is nearer the file's turn than any other
///   quarter turn had been stood up, and is drawn exactly as before. The same
///   goes for a clip stretched by hand to the file's pixel aspect.
/// - **Keyframes too.** A clip stood up by hand and then turned a little over
///   its length has every keyframe near the file's turn, and is given the turn
///   back at each; one that spins through other quarter turns was not stood
///   up, and turns with its picture like any other.
///
/// Changes the project in place, which is right only where it is being
/// loaded: the clips are moved to the picture as it now is, not edited.
/// Returns how many clips were changed.
std::size_t followPictureChange(Project& project, MediaRefId media, const PictureChange& change);

/// Bring a media's saved probe up to what this build records, from `fresh` --
/// a probe of its file just made -- and carry its clips over to the picture as
/// it is drawn now (followPictureChange).
///
/// Only the facts a later revision added are taken: pixel aspect and rotation.
/// And only from a file the size the project saved: one of another size is
/// another file, and nothing is changed. A media with no picture has nothing
/// here to catch up. Returns whether the probe was brought up to date; one
/// already current is left as it is.
bool catchUpSavedProbe(Project& project, MediaRefId media, const media::MediaInfo& fresh);

}  // namespace zaro::model
