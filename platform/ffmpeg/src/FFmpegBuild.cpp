#include "zaro/platform/ffmpeg/FFmpegBuild.h"

#include <algorithm>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Ffi.h"

namespace zaro::platform::ffmpeg {

FFmpegBuild ffmpegBuild() {
    FFmpegBuild build;
    build.version = av_version_info();
    build.licence = avcodec_license();

    // External libraries FFmpeg names without the lib- prefix. Everything else
    // it can link is --enable-lib<name>. The rest of its switches are its own
    // features, or interfaces to the operating system and its drivers --
    // mediafoundation, vaapi, cuda -- which are not other people's code inside
    // this program.
    constexpr std::string_view kNamedOtherwise[] = {
        "zlib", "bzlib",  "lzma", "iconv",  "gnutls",       "openssl",     "gmp",
        "sdl2", "ladspa", "lv2",  "frei0r", "pocketsphinx", "chromaprint", "openal"};

    std::istringstream words{avcodec_configuration()};
    std::string word;
    while (words >> word) {
        constexpr std::string_view kEnable = "--enable-";
        if (!word.starts_with(kEnable)) {
            continue;
        }
        const std::string name = word.substr(kEnable.size());
        if (name == "nonfree") {
            build.nonfree = true;
            continue;
        }
        const bool external = name.starts_with("lib") ||
                              std::find(std::begin(kNamedOtherwise), std::end(kNamedOtherwise),
                                        name) != std::end(kNamedOtherwise);
        if (external && std::find(build.externalLibraries.begin(), build.externalLibraries.end(),
                                  name) == build.externalLibraries.end()) {
            build.externalLibraries.push_back(name);
        }
    }
    return build;
}

}  // namespace zaro::platform::ffmpeg
