#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/media/VideoFrame.h"

using namespace zaro;

namespace {

media::VideoStreamInfo stored(std::int32_t width, std::int32_t height, time::Rational aspect) {
    media::VideoStreamInfo video;
    video.width = width;
    video.height = height;
    video.pixelAspect = aspect;
    return video;
}

}  // namespace

TEST_CASE("A stream's picture size is its storage stretched by its pixels", "[media][aspect]") {
    SECTION("square pixels change nothing") {
        const auto video = stored(1920, 1080, time::Rational{1, 1});
        CHECK(video.displayWidth() == 1920);
        CHECK(video.displayHeight() == 1080);
    }
    SECTION("HDV: 1440 pixels each 4/3 wide are a 1920-wide picture") {
        const auto video = stored(1440, 1080, time::Rational{4, 3});
        CHECK(video.displayWidth() == 1920);
        CHECK(video.displayHeight() == 1080);
    }
    SECTION("DV: narrow pixels make a narrower picture, rounded to an even width") {
        // 720 * 10/11 is 654.5; a sequence made from it has to be even.
        const auto video = stored(720, 480, time::Rational{10, 11});
        CHECK(video.displayWidth() == 654);
        CHECK(video.displayHeight() == 480);
    }
    SECTION("an aspect nobody filled in is taken as square") {
        CHECK(stored(1280, 720, time::Rational{}).displayWidth() == 1280);
    }
}

TEST_CASE("A frame is drawn at its picture's size unless it is told otherwise", "[media][aspect]") {
    media::VideoFrame frame = media::VideoFrame::allocate(240, 180, media::PixelFormat::YUV420P);
    CHECK(frame.displayWidth() == 240);

    // What the decoder sets from the file: the frame then knows its own shape,
    // whoever reads it, and a project saved before the aspect was recorded is
    // drawn right as well.
    frame.setPixelAspect(time::Rational{4, 3});
    CHECK(frame.displayWidth() == 320);
    CHECK(frame.displayHeight() == 180);

    // What a proxy's provider says, which wins: the size of the original.
    frame.setDisplaySize(640, 360);
    CHECK(frame.displayWidth() == 640);
    CHECK(frame.displayHeight() == 360);
    CHECK(frame.clone().displayWidth() == 640);
}
