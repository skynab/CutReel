// What the FFmpeg this program loaded says about itself.
#pragma once

#include <string>
#include <vector>

namespace zaro::platform::ffmpeg {

/// FFmpeg's own account of the copy in use, asked at run time.
///
/// For the Third-Party Licences window, which lists what a build is made of.
/// The notice says what the Windows build pins; on Linux and macOS FFmpeg is
/// the distribution's or Homebrew's, and only the library itself knows which
/// version it is, which licence its build is under, and which other libraries
/// it was built with.
struct FFmpegBuild {
    /// The release, as FFmpeg spells it: "9.0.1", or a git description.
    std::string version;
    /// avcodec's licence: "GPL version 2 or later" for a GPL build.
    std::string licence;
    /// The other libraries it was configured with, from its `--enable-lib...`
    /// switches and the few external ones named otherwise: libx264, zlib.
    std::vector<std::string> externalLibraries;
    /// Built with --enable-nonfree. Such a build may not be distributed at
    /// all, so the window says so if it ever finds one.
    bool nonfree{false};
};

[[nodiscard]] FFmpegBuild ffmpegBuild();

}  // namespace zaro::platform::ffmpeg
