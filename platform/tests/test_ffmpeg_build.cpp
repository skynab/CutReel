#include <algorithm>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "zaro/platform/ffmpeg/FFmpegBuild.h"

TEST_CASE("FFmpeg says which build of it this is", "[licences]") {
    const auto build = zaro::platform::ffmpeg::ffmpegBuild();
    CHECK_FALSE(build.version.empty());
    // Every build CutReel ships links x264, which only a GPL build of FFmpeg
    // may: the licence position rests on this, so it is checked rather than
    // assumed of whatever FFmpeg the machine provides.
    INFO("licence: " << build.licence);
    CHECK(build.licence.find("GPL") != std::string::npos);
    CHECK(build.licence.find("LGPL") == std::string::npos);
    const auto has = [&](const std::string& name) {
        return std::find(build.externalLibraries.begin(), build.externalLibraries.end(), name) !=
               build.externalLibraries.end();
    };
    CHECK(has("libx264"));
    // A nonfree build may not be given to anybody, so finding one is a
    // failure of the build machine, not a detail.
    CHECK_FALSE(build.nonfree);
}
