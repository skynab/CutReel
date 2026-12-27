#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/media/Rotation.h"
#include "zaro/core/media/VideoFrame.h"

using namespace zaro;

TEST_CASE("A display rotation is drawn as the nearest quarter turn clockwise",
          "[media][rotation]") {
    CHECK(media::quarterTurn(0) == 0);
    CHECK(media::quarterTurn(90) == 90);
    CHECK(media::quarterTurn(180) == 180);
    CHECK(media::quarterTurn(270) == 270);
    // Anticlockwise, and past a full turn, are the same turns.
    CHECK(media::quarterTurn(-90) == 270);
    CHECK(media::quarterTurn(450) == 90);
    // Between quarter turns, the nearest one.
    CHECK(media::quarterTurn(44) == 0);
    CHECK(media::quarterTurn(46) == 90);
    CHECK(media::quarterTurn(359) == 0);

    CHECK(media::isSideways(90));
    CHECK(media::isSideways(-90));
    CHECK_FALSE(media::isSideways(180));
    CHECK_FALSE(media::isSideways(0));
}

TEST_CASE("A stream stored on its side is a picture the other way round", "[media][rotation]") {
    // A phone's portrait video: the sensor's 1920x1080, turned 90 clockwise to
    // be seen, which makes it a 1080x1920 picture.
    media::VideoStreamInfo video;
    video.width = 1920;
    video.height = 1080;
    video.rotationDegrees = 90;
    CHECK(video.displayWidth() == 1080);
    CHECK(video.displayHeight() == 1920);

    // Upside down is still landscape.
    video.rotationDegrees = 180;
    CHECK(video.displayWidth() == 1920);
    CHECK(video.displayHeight() == 1080);

    // Anamorphic and sideways: the pixels' shape stretches the stored width,
    // which the turn makes the height.
    video.width = 1440;
    video.pixelAspect = time::Rational{4, 3};
    video.rotationDegrees = 270;
    CHECK(video.displayWidth() == 1080);
    CHECK(video.displayHeight() == 1920);
}

TEST_CASE("A frame knows which way up it is drawn", "[media][rotation]") {
    media::VideoFrame frame = media::VideoFrame::allocate(320, 180, media::PixelFormat::YUV420P);
    CHECK(frame.rotation() == 0);

    frame.setRotation(-90);
    CHECK(frame.rotation() == 270);
    CHECK(frame.displayWidth() == 180);
    CHECK(frame.displayHeight() == 320);
    CHECK(frame.clone().rotation() == 270);

    // A provider's size wins over the turn, as it does over the aspect: a
    // proxy is made the right way up and told its original's picture size.
    frame.setDisplaySize(90, 160);
    CHECK(frame.displayWidth() == 90);
    CHECK(frame.displayHeight() == 160);
}

TEST_CASE("A proxy made on its side owes its original's turn", "[media][rotation][proxy]") {
    // A phone's portrait clip: stored 1920x1080, turned 90 to be seen.
    const media::PictureShape portrait{1080, 1920, 90};

    // Made before proxies were upright: the stored frame, smaller, no turn of
    // its own -- landscape, where the picture is portrait.
    CHECK(media::owedTurn(portrait, 960, 540) == 90);
    CHECK(media::owedTurn(media::PictureShape{1080, 1920, 270}, 960, 540) == 270);
    // A picture stored portrait and turned to be landscape, the other way about.
    CHECK(media::owedTurn(media::PictureShape{1920, 1080, 90}, 540, 960) == 90);

    // Made upright, or carrying the turn itself: already the picture's shape.
    CHECK(media::owedTurn(portrait, 540, 960) == 0);

    // What the shape cannot tell. A half turn leaves a proxy the same shape
    // made either way, and so does a square picture.
    CHECK(media::owedTurn(media::PictureShape{1920, 1080, 180}, 960, 540) == 0);
    CHECK(media::owedTurn(media::PictureShape{1080, 1080, 90}, 540, 540) == 0);
    // And a picture that is not turned owes nothing, whatever it is given.
    CHECK(media::owedTurn(media::PictureShape{1920, 1080, 0}, 540, 960) == 0);
}

TEST_CASE("A frame of a proxy is shown as the picture it stands in for",
          "[media][rotation][proxy]") {
    media::VideoStreamInfo original;
    original.width = 1920;
    original.height = 1080;
    original.rotationDegrees = 90;
    const media::PictureShape picture = original.shape();
    CHECK(picture.width == 1080);
    CHECK(picture.height == 1920);
    CHECK(picture.rotation == 90);

    // An old proxy, on its side: turned, and drawn at the original's size.
    media::VideoFrame old = media::VideoFrame::allocate(960, 540, media::PixelFormat::YUV420P);
    old.standInFor(picture);
    CHECK(old.rotation() == 90);
    CHECK(old.displayWidth() == 1080);
    CHECK(old.displayHeight() == 1920);
    // A second ask must not turn it again.
    old.standInFor(picture);
    CHECK(old.rotation() == 90);

    // A new one, upright: sized, not turned.
    media::VideoFrame upright = media::VideoFrame::allocate(540, 960, media::PixelFormat::YUV420P);
    upright.standInFor(picture);
    CHECK(upright.rotation() == 0);
    CHECK(upright.displayWidth() == 1080);
    CHECK(upright.displayHeight() == 1920);
}
