#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "zaro/core/Error.h"
#include "zaro/core/media/Decoder.h"
#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/media/VideoFrame.h"
#include "zaro/core/media/Waveform.h"

namespace zaro::model {
class Project;
}

/// The FFmpeg backend. This is the only part of the codebase that includes
/// libav* headers; everything above it sees the interfaces in core/media.
namespace zaro::platform::ffmpeg {

/// Read a file's structure without decoding any of it.
[[nodiscard]] Result<media::MediaInfo> probe(const std::string& path);

/// Bring the probes a loaded project saved up to what this build records.
///
/// A project keeps what was learned about each file when it was imported and
/// never probes it again on opening, so one saved before pixel aspect and
/// rotation were kept says every clip is square and upright for good. A
/// phone's portrait clip stands in it as landscape: its filmstrip cells are
/// the wrong shape, an old proxy of it is drawn on its side, and smart render
/// copies the file into an export whole -- a portrait video out of a landscape
/// sequence, where the monitor showed the picture inside the sequence's frame.
///
/// Every file whose probe is older than kProbeRevision is probed again, and
/// those two facts alone are taken -- and only when it is still the size it
/// was, so it is the same file. Everything else stays as the project had it.
/// A file that is not there, or not the same, is left as it is and tried again
/// the next time the project is opened, or when it is relinked (see
/// edit::makeRelinkMedia).
///
/// The build that saved such a project drew those files' stored pixels as they
/// were, and its clips were set up against that picture. Each file's clips are
/// carried over to the picture as it is drawn now (model::followPictureChange),
/// so a portrait clip somebody stood up by hand is not turned a second time.
///
/// Call it straight after loading. Returns how many were brought up to date.
std::size_t catchUpSavedProbes(model::Project& project);

[[nodiscard]] Result<std::unique_ptr<media::VideoDecoder>> openVideoDecoder(
    const std::string& path, const media::DecoderOptions& options = {});

/// `outputSampleRate` resamples on the way out; unset delivers the file's own
/// rate. Channel order and float format are always canonical.
[[nodiscard]] Result<std::unique_ptr<media::AudioDecoder>> openAudioDecoder(
    const std::string& path, const media::DecoderOptions& options = {},
    std::optional<time::Rational> outputSampleRate = std::nullopt);

/// Write a frame to a PNG, converting to RGB through the frame's own colour
/// tags so limited-range and BT.601 material does not come out shifted.
[[nodiscard]] Status writePng(const media::VideoFrame& frame, const std::string& path);

/// Write a frame's planes verbatim, rows packed with no stride padding. This is
/// the form `ffmpeg -f rawvideo` produces, which makes byte-for-byte comparison
/// against FFmpeg's own decoder possible.
[[nodiscard]] Status writeRawPlanes(const media::VideoFrame& frame, const std::string& path);

/// Decode a file's audio and reduce it to peaks.
///
/// Reads the whole stream, so it is slow enough to belong on a background
/// thread and is why the result is cached.
///
/// `keepGoing` is polled while decoding; returning false abandons the work and
/// reports `ErrorCode::Cancelled`. Without it, quitting an application during a
/// scan means either waiting for a two-hour file to finish or killing a thread
/// mid-decode, and neither is acceptable.
[[nodiscard]] Result<media::Waveform> buildWaveform(const std::string& path,
                                                    std::int64_t samplesPerBucket = 512,
                                                    const std::function<bool()>& keepGoing = {});

/// Peaks on disk, keyed by a file's quick content hash.
///
/// The cache is what makes waveforms usable: generating them takes about as
/// long as decoding the audio, which is unacceptable every time a project is
/// opened and fine once. A stale entry is not a correctness problem -- the key
/// includes size and modification time, so an edited file simply misses and is
/// rebuilt.
class WaveformStore {
public:
    explicit WaveformStore(std::string directory);

    /// From memory, then from disk, then by decoding. Whatever it takes.
    ///
    /// A cancelled build is never written to the cache: a truncated waveform on
    /// disk would be a wrong answer that persists across restarts.
    [[nodiscard]] Result<media::Waveform> get(const std::string& path,
                                              std::int64_t samplesPerBucket = 512,
                                              const std::function<bool()>& keepGoing = {});

    [[nodiscard]] const std::string& directory() const noexcept { return directory_; }

private:
    std::string directory_;
};

/// Route libav's own logging into ours, and quieten it. Call once at startup.
void installLogHandler(bool verbose = false);

}  // namespace zaro::platform::ffmpeg
