#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "zaro/core/Error.h"
#include "zaro/core/model/Ids.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/time/Rational.h"

namespace zaro::io {

/// CMX 3600 edit decision lists.
///
/// The oldest interchange there is, and still the first one a grading suite or
/// an online conform asks for: a plain-text list of events, each naming a
/// source, its in and out, and where it lands in the record. It describes a cut
/// and nothing about how it looks, which is exactly why it has outlived every
/// richer format -- there is nothing in it for two programs to disagree about.
///
/// **One picture track, and the first two sound tracks.** A list has one video
/// channel and, for sound, A and A2. So it is written for one picture track,
/// the one asked for, with the sequence's first two sound tracks beside it. A
/// sequence of several picture tracks is several lists, one per track, which
/// is how a conform takes them anyway.
///
/// **Every timecode is counted at one rate, and the file never says which.**
/// `FCM:` says drop frame or not and nothing more, so a reader has to be told
/// the rate. Source timecode is written at the sequence's rate too, from the
/// file's first frame: this program does not read the timecode a camera
/// stamps into a file, so the honest count is the one that starts at zero,
/// and a source at another rate is counted to its nearest frame. Like
/// `PremiereXml.cpp` it is never drop frame, because the model has no
/// drop-frame flag to say it was. A list from elsewhere that is drop frame
/// is read as one.
///
/// **A dissolve starts at its edit.** In a list, the incoming event's record in
/// is where the blend begins, and the outgoing shot plays on past its own out
/// point for the length of it. This model keeps the cut inside the span
/// instead. So a span is written as the list must have it -- the outgoing
/// event ending where the blend starts, the incoming one beginning there --
/// which puts the same picture on the screen, and where the cut really was
/// rides in a `* ZARO:` comment beside it. Any other reader steps over a
/// comment; this one puts the cut back.
///
/// ### What survives a round trip
///
/// Clip positions, source trims, names and the files they read; picture with
/// linked sound, as one event; cross fades, as dissolves and wipes, with
/// their kind, pacing, direction and softness in the comment; the sequence's
/// name, rate, size and start timecode. Speed changes survive as a
/// consequence of both ranges being written, as they do in `PremiereXml.h`.
///
/// ### What does not
///
/// Everything a list has no event for: titles and other generated clips,
/// nested sequences and adjustment layers, which have no source to name;
/// disabled clips, because a list is what plays; fades, markers, track mute
/// and lock, grades, effects, keyframes and reversed playback; picture tracks
/// past the one written and sound tracks past the second. An `M2` speed line
/// from another program is not read, so speed is only what the two ranges say.

/// The sequence a list describes, beyond its events: what a reader has to be
/// told, since the format states none of it.
struct EdlFormat {
    time::Rational rate{time::rates::fps25};
    std::int32_t width{1920};
    std::int32_t height{1080};
};

/// Write one picture track of a sequence as a list, with its first two sound
/// tracks. An empty `video` is the sequence's first picture track.
[[nodiscard]] Result<std::string> writeEdl(const model::Project& project,
                                           model::SequenceId sequence, model::TrackId video = {});

/// What a list this program wrote says about its sequence, from the comment
/// it leaves at the top. Empty for a list from anywhere else, whose rate has
/// to come from somebody who knows it.
[[nodiscard]] std::optional<EdlFormat> statedEdlFormat(const std::string& text);

/// Read a list into a project of its own, counting every timecode at
/// `format.rate`. A project rather than a sequence, for the reason `readOtio`
/// gives.
[[nodiscard]] Result<model::Project> readEdl(const std::string& text, const EdlFormat& format);

[[nodiscard]] Status saveEdl(const model::Project& project, model::SequenceId sequence,
                             const std::string& path, model::TrackId video = {});
[[nodiscard]] Result<std::string> loadEdlText(const std::string& path);

}  // namespace zaro::io
