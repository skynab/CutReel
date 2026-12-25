#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/model/PictureChange.h"
#include "zaro/core/render/Compositing.h"
#include "zaro/core/render/Resample.h"

#include "ModelFixtures.h"

using namespace zaro;
using Catch::Approx;
using zaro::testing::Fixture;

namespace {

/// A file's stored pixels, every one of them different, so a picture drawn
/// turned, mirrored or shifted cannot match one drawn right by accident.
render::RgbaImage storedPicture(std::int32_t width = 64, std::int32_t height = 36) {
    render::RgbaImage image{width, height};
    for (std::int32_t y = 0; y < height; ++y) {
        render::Rgba* row = image.row(y);
        for (std::int32_t x = 0; x < width; ++x) {
            row[x] = render::Rgba{(static_cast<float>(x) + 0.5F) / static_cast<float>(width),
                                  (static_cast<float>(y) + 0.5F) / static_cast<float>(height),
                                  ((x / 8) + (y / 8)) % 2 == 0 ? 0.25F : 0.75F, 1.0F};
        }
    }
    return image;
}

render::RgbaImage drawn(const render::RgbaImage& source, const model::Transform& transform,
                        std::int32_t width, std::int32_t height) {
    render::RgbaImage frame{width, height};
    render::drawTransformed(source, frame, transform);
    return frame;
}

/// The furthest any channel of any pixel is from the other picture's.
float furthestApart(const render::RgbaImage& a, const render::RgbaImage& b) {
    REQUIRE(a.width() == b.width());
    REQUIRE(a.height() == b.height());
    float furthest = 0.0F;
    for (std::int32_t y = 0; y < a.height(); ++y) {
        for (std::int32_t x = 0; x < a.width(); ++x) {
            const render::Rgba p = a.row(y)[x];
            const render::Rgba q = b.row(y)[x];
            furthest = std::max({furthest, std::abs(p.r - q.r), std::abs(p.g - q.g),
                                 std::abs(p.b - q.b), std::abs(p.a - q.a)});
        }
    }
    return furthest;
}

float lit(const render::RgbaImage& image) {
    float total = 0.0F;
    for (std::int32_t y = 0; y < image.height(); ++y) {
        for (std::int32_t x = 0; x < image.width(); ++x) {
            total += image.row(y)[x].a;
        }
    }
    return total;
}

model::Clip& placed(Fixture& f, model::Clip clip, model::TrackId track) {
    const model::ClipId id = clip.id;
    f.track(track).insert(std::move(clip));
    return *f.track(track).find(id);
}

model::Keyframe key(Fixture& f, std::int64_t sourceFrame, double value) {
    model::Keyframe out;
    out.time = f.at(sourceFrame);
    out.value = value;
    out.interpolation = model::Interpolation::Bezier;
    out.out.dy = value / 4.0;
    out.in.dy = -value / 8.0;
    return out;
}

}  // namespace

TEST_CASE("A clip turned by hand to stand its picture up is drawn as it was", "[model][rotation]") {
    // A phone's portrait clip was drawn on its side, and turning the clip was
    // the only way to stand it up. Drawn the right way up now, that turn on top
    // of the file's would lay it down again -- so it is given back, and the
    // picture is the one somebody framed, to the pixel.
    const auto [turn, own] = GENERATE(table<std::int32_t, double>({{90, 90.0},
                                                                   {90, -270.0},
                                                                   {90, 92.0},
                                                                   {180, 180.0},
                                                                   {180, -183.0},
                                                                   {270, 270.0},
                                                                   {270, -90.0}}));
    CAPTURE(turn, own);
    Fixture f;
    model::Clip setUp = f.clip(0, 50);
    setUp.transform.rotationDegrees = own;
    setUp.transform.scaleX = 0.6;
    setUp.transform.scaleY = 0.5;
    setUp.transform.anchorX = 4.0;
    setUp.transform.anchorY = -3.0;
    // Off the pixel grid. A crop keeps its left and top edges and not its
    // right and bottom ones, so a sample landing exactly on the picture's edge
    // is kept on one side and dropped on the other -- which side it is turns
    // with the picture, and that is the crop's rule, not what is under test.
    setUp.transform.positionX = 2.37;
    setUp.transform.positionY = 1.71;
    setUp.transform.cropLeft = 10.0;
    setUp.transform.cropBottom = 5.0;
    const model::Transform before = setUp.transform;
    const model::ClipId id = placed(f, setUp, f.v1).id;

    CHECK(model::followPictureChange(f.project, f.longMedia, {turn, 1.0}) == 1);

    const model::Transform after = f.track(f.v1).find(id)->transform;
    // What is left of the clip's own turn is the tilt beyond standing it up.
    CHECK(media::quarterTurn(static_cast<std::int32_t>(std::lround(after.rotationDegrees))) == 0);
    CHECK(std::abs(after.rotationDegrees) < 45.0);

    const render::RgbaImage stored = storedPicture();
    const render::RgbaImage wasSeen = drawn(stored, before, 64, 36);
    const render::RgbaImage isSeen = drawn(render::rotatedClockwise(stored, turn), after, 64, 36);
    REQUIRE(lit(wasSeen) > 100.0F);
    CHECK(furthestApart(wasSeen, isSeen) < 1e-4F);
}

TEST_CASE("A clip left on its side is stood up with its framing", "[model][rotation]") {
    // Not turned by hand, so the picture turns, and what the clip says about
    // its picture -- the point it turns about, the edge it crops, the side it
    // stretches -- goes with it. In a square frame, centred, that is the very
    // picture it was, a quarter turn round.
    const std::int32_t turn = GENERATE(90, 180, 270);
    CAPTURE(turn);
    Fixture f;
    model::Clip setUp = f.clip(0, 50);
    setUp.transform.rotationDegrees = 10.0;
    setUp.transform.scaleX = 0.8;
    setUp.transform.scaleY = 0.6;
    setUp.transform.anchorX = 4.0;
    setUp.transform.anchorY = -3.0;
    setUp.transform.cropTop = 15.0;
    setUp.transform.cropRight = 5.0;
    const model::Transform before = setUp.transform;
    const model::ClipId id = placed(f, setUp, f.v1).id;

    CHECK(model::followPictureChange(f.project, f.longMedia, {turn, 1.0}) == 1);

    const model::Transform after = f.track(f.v1).find(id)->transform;
    CHECK(after.rotationDegrees == 10.0);

    const render::RgbaImage stored = storedPicture();
    const render::RgbaImage wasSeen = drawn(stored, before, 64, 64);
    const render::RgbaImage isSeen = drawn(render::rotatedClockwise(stored, turn), after, 64, 64);
    REQUIRE(lit(wasSeen) > 100.0F);
    CHECK(furthestApart(render::rotatedClockwise(wasSeen, turn), isSeen) < 1e-4F);
}

TEST_CASE("Keyframes about a picture follow it as it is stood up", "[model][rotation]") {
    Fixture f;
    model::Clip setUp = f.clip(0, 50);
    setUp.transform.rotationDegrees = 90.0;
    setUp.transform.scaleY = 0.55;
    // In source time: the clip starts 500 frames into its file.
    setUp.animation.curve(model::Param::ScaleX).set(key(f, 500, 0.5));
    setUp.animation.curve(model::Param::ScaleX).set(key(f, 540, 0.7));
    setUp.animation.curve(model::Param::AnchorX).set(key(f, 505, -4.0));
    setUp.animation.curve(model::Param::AnchorX).set(key(f, 530, 6.0));
    setUp.animation.curve(model::Param::CropLeft).set(key(f, 500, 0.0));
    setUp.animation.curve(model::Param::CropLeft).set(key(f, 545, 20.0));
    const model::Clip before = setUp;
    const model::ClipId id = placed(f, setUp, f.v1).id;

    SECTION("a clip turned by hand is drawn as it was all the way through") {
        CHECK(model::followPictureChange(f.project, f.longMedia, {90, 1.0}) == 1);
        const model::Clip& after = *f.track(f.v1).find(id);
        CHECK(after.transform.rotationDegrees == 0.0);
        CHECK(after.animation.find(model::Param::ScaleY) != nullptr);
        CHECK(after.animation.find(model::Param::ScaleX) == nullptr);

        const render::RgbaImage stored = storedPicture();
        const render::RgbaImage turned = render::rotatedClockwise(stored, 90);
        for (const std::int64_t frame : {0, 3, 12, 25, 33, 49}) {
            CAPTURE(frame);
            const render::RgbaImage wasSeen =
                drawn(stored, before.transformAt(f.at(frame)), 64, 36);
            const render::RgbaImage isSeen = drawn(turned, after.transformAt(f.at(frame)), 64, 36);
            REQUIRE(lit(wasSeen) > 100.0F);
            CHECK(furthestApart(wasSeen, isSeen) < 1e-4F);
        }
    }
    SECTION("so is one stood up and then turned a little over its length") {
        model::Clip& tilted = *f.track(f.v1).find(id);
        tilted.animation.curve(model::Param::RotationDegrees).set(key(f, 500, -275.0));
        tilted.animation.curve(model::Param::RotationDegrees).set(key(f, 540, -265.0));
        const model::Clip tiltedBefore = tilted;
        CHECK(model::followPictureChange(f.project, f.longMedia, {90, 1.0}) == 1);
        const model::Clip& after = *f.track(f.v1).find(id);
        const auto& keys = after.animation.find(model::Param::RotationDegrees)->keyframes();
        REQUIRE(keys.size() == 2);
        // The same move, about upright rather than three quarters round.
        CHECK(keys[0].value == Approx(-5.0));
        CHECK(keys[1].value == Approx(5.0));

        const render::RgbaImage stored = storedPicture();
        const render::RgbaImage turned = render::rotatedClockwise(stored, 90);
        for (const std::int64_t frame : {0, 12, 25, 49}) {
            CAPTURE(frame);
            const render::RgbaImage wasSeen =
                drawn(stored, tiltedBefore.transformAt(f.at(frame)), 64, 36);
            const render::RgbaImage isSeen = drawn(turned, after.transformAt(f.at(frame)), 64, 36);
            REQUIRE(lit(wasSeen) > 100.0F);
            CHECK(furthestApart(wasSeen, isSeen) < 1e-4F);
        }
    }
    SECTION("a clip that spins was not stood up, and turns with its picture") {
        // A turn that passes through upright and on is a move, not a
        // correction: it keeps its keyframes, and the picture under it stands.
        model::Clip& spun = *f.track(f.v1).find(id);
        spun.animation.curve(model::Param::RotationDegrees).set(key(f, 500, 0.0));
        spun.animation.curve(model::Param::RotationDegrees).set(key(f, 540, 180.0));
        const model::Clip spunBefore = spun;
        CHECK(model::followPictureChange(f.project, f.longMedia, {90, 1.0}) == 1);
        const model::Clip& after = *f.track(f.v1).find(id);
        CHECK(after.animation.find(model::Param::RotationDegrees)->keyframes() ==
              spunBefore.animation.find(model::Param::RotationDegrees)->keyframes());
        CHECK(after.transform.rotationDegrees == 90.0);

        const render::RgbaImage stored = storedPicture();
        const render::RgbaImage turned = render::rotatedClockwise(stored, 90);
        for (const std::int64_t frame : {0, 12, 25, 49}) {
            CAPTURE(frame);
            const render::RgbaImage wasSeen =
                drawn(stored, spunBefore.transformAt(f.at(frame)), 64, 64);
            const render::RgbaImage isSeen = drawn(turned, after.transformAt(f.at(frame)), 64, 64);
            REQUIRE(lit(wasSeen) > 100.0F);
            CHECK(furthestApart(render::rotatedClockwise(wasSeen, 90), isSeen) < 1e-4F);
        }
    }
}

TEST_CASE("A clip stretched by hand to its file's pixel aspect gives the stretch back",
          "[model][aspect]") {
    // HDV was drawn squeezed, and widening the clip was how to unsqueeze it.
    // Drawn the shape it is now, the picture is already that wide.
    Fixture f;
    model::Clip byHand = f.clip(0, 50);
    byHand.transform.scaleX = 1.333;  // as typed: 133.3%
    byHand.transform.anchorX = 6.0;
    byHand.transform.cropLeft = 10.0;
    byHand.animation.curve(model::Param::AnchorX).set(key(f, 500, 3.0));
    model::Clip leftSqueezed = f.clip(60, 50);
    leftSqueezed.transform.scaleX = 0.5;
    leftSqueezed.transform.scaleY = 0.5;
    leftSqueezed.transform.anchorX = -9.0;
    const model::ClipId handId = placed(f, byHand, f.v1).id;
    const model::ClipId leftId = placed(f, leftSqueezed, f.v1).id;

    CHECK(model::followPictureChange(f.project, f.longMedia, {0, 4.0 / 3.0}) == 2);

    const model::Clip& hand = *f.track(f.v1).find(handId);
    CHECK(hand.transform.scaleX == Approx(0.99975));
    CHECK(hand.transform.scaleY == 1.0);
    // A point on the picture is as far across it as it was, in wider pixels.
    CHECK(hand.transform.anchorX == Approx(8.0));
    const model::Keyframe& anchorKey = hand.animation.find(model::Param::AnchorX)->keyframes()[0];
    CHECK(anchorKey.value == Approx(4.0));
    CHECK(anchorKey.out.dy == Approx(1.0));
    CHECK(anchorKey.out.dx == Approx(1.0 / 3.0));
    // A crop is a share of the side, which is the same share of a wider one.
    CHECK(hand.transform.cropLeft == 10.0);

    const model::Clip& left = *f.track(f.v1).find(leftId);
    CHECK(left.transform.scaleX == 0.5);
    CHECK(left.transform.anchorX == Approx(-12.0));
}

TEST_CASE("A stretch by hand that grows over the clip is given back at every keyframe",
          "[model][aspect]") {
    Fixture f;
    model::Clip zoom = f.clip(0, 50);
    zoom.animation.curve(model::Param::ScaleX).set(key(f, 500, 4.0 / 3.0));
    zoom.animation.curve(model::Param::ScaleX).set(key(f, 540, 1.6));
    zoom.animation.curve(model::Param::ScaleY).set(key(f, 500, 1.0));
    zoom.animation.curve(model::Param::ScaleY).set(key(f, 540, 1.2));
    model::Clip widening = f.clip(60, 50);
    widening.animation.curve(model::Param::ScaleX).set(key(f, 500, 4.0 / 3.0));
    widening.animation.curve(model::Param::ScaleX).set(key(f, 540, 2.0));
    const model::ClipId zoomId = placed(f, zoom, f.v1).id;
    const model::Clip wideningBefore = placed(f, widening, f.v1);

    CHECK(model::followPictureChange(f.project, f.longMedia, {0, 4.0 / 3.0}) == 1);

    // The same zoom, on a picture that is already the right shape.
    const auto& keys =
        f.track(f.v1).find(zoomId)->animation.find(model::Param::ScaleX)->keyframes();
    REQUIRE(keys.size() == 2);
    CHECK(keys[0].value == Approx(1.0));
    CHECK(keys[1].value == Approx(1.2));
    CHECK(keys[1].out.dy == Approx(1.2 / 4.0));
    // Wider than the file's aspect at the end: a move, not a correction.
    CHECK(*f.track(f.v1).find(wideningBefore.id) == wideningBefore);
}

TEST_CASE("Only clips that draw the file's picture follow it", "[model][rotation]") {
    Fixture f;
    const model::MediaRefId other = f.addMedia("other.mov", 1000);
    model::Clip turned = f.clip(0, 50);
    turned.transform.rotationDegrees = 90.0;
    model::Clip elsewhere = f.clip(60, 50, 0, other);
    elsewhere.transform.rotationDegrees = 90.0;
    model::Clip sound = f.clip(0, 50);
    sound.transform.anchorX = 5.0;
    model::Clip title = f.clip(120, 50);
    title.graphic.kind = model::GraphicKind::Text;
    title.transform.rotationDegrees = 90.0;
    const model::ClipId turnedId = placed(f, turned, f.v1).id;
    const model::Clip elsewhereBefore = placed(f, elsewhere, f.v1);
    const model::Clip soundBefore = placed(f, sound, f.a1);
    const model::Clip titleBefore = placed(f, title, f.v2);

    CHECK(model::followPictureChange(f.project, f.longMedia, {90, 1.0}) == 1);
    CHECK(f.track(f.v1).find(turnedId)->transform.rotationDegrees == 0.0);
    CHECK(*f.track(f.v1).find(elsewhereBefore.id) == elsewhereBefore);
    CHECK(*f.track(f.a1).find(soundBefore.id) == soundBefore);
    CHECK(*f.track(f.v2).find(titleBefore.id) == titleBefore);

    SECTION("and nothing moves when the picture does not") {
        CHECK(model::followPictureChange(f.project, f.longMedia, {0, 1.0}) == 0);
        CHECK(model::followPictureChange(f.project, f.longMedia, {360, 1.0}) == 0);
        CHECK(f.track(f.v1).find(turnedId)->transform.rotationDegrees == 0.0);
    }
}

namespace {

/// What a phone's portrait file says when it is read now: stored landscape,
/// with the turn that stands it up.
media::MediaInfo readNow(std::int32_t width = 1920, std::int32_t height = 1080) {
    media::MediaInfo info;
    media::VideoStreamInfo video;
    video.width = width;
    video.height = height;
    video.rotationDegrees = 90;
    info.videoStreams.push_back(video);
    return info;
}

/// A media saved by a build that recorded no turn, with a clip on it somebody
/// stood up by hand.
model::ClipId savedLongAgo(Fixture& f) {
    for (model::MediaRef& media : f.project.mediaMutable()) {
        if (media.id == f.longMedia) {
            media.info.revision = 1;
        }
    }
    model::Clip clip = f.clip(0, 50);
    clip.transform.rotationDegrees = 90.0;
    return placed(f, clip, f.v1).id;
}

const model::MediaRef& longMedia(const Fixture& f) {
    return *f.project.findMedia(f.longMedia);
}

}  // namespace

TEST_CASE("A saved probe caught up from its file carries its clips over",
          "[model][rotation][probe]") {
    Fixture f;
    const model::ClipId id = savedLongAgo(f);
    const auto turn = [&] { return f.track(f.v1).find(id)->transform.rotationDegrees; };

    SECTION("from the same file") {
        CHECK(model::catchUpSavedProbe(f.project, f.longMedia, readNow()));
        CHECK(longMedia(f).info.revision == media::kProbeRevision);
        CHECK(longMedia(f).info.primaryVideo()->rotationDegrees == 90);
        CHECK(turn() == 0.0);
        // Once: a probe that is current is not caught up again, which would
        // take the turn off a second time.
        CHECK_FALSE(model::catchUpSavedProbe(f.project, f.longMedia, readNow()));
        CHECK(turn() == 0.0);
    }
    SECTION("not from a file of another size, which is another file") {
        CHECK_FALSE(model::catchUpSavedProbe(f.project, f.longMedia, readNow(1280, 720)));
        CHECK(longMedia(f).info.revision == 1);
        CHECK(turn() == 90.0);
    }
    SECTION("not from one with no picture") {
        CHECK_FALSE(model::catchUpSavedProbe(f.project, f.longMedia, media::MediaInfo{}));
        CHECK(turn() == 90.0);
    }
}

TEST_CASE("A file found again by relinking is caught up in the same step",
          "[model][rotation][relink]") {
    // Missing when its project was opened, so never caught up: its clips stand
    // as the build that saved them drew it until it is found.
    Fixture f;
    const model::ClipId id = savedLongAgo(f);
    const auto turn = [&] { return f.track(f.v1).find(id)->transform.rotationDegrees; };
    const std::filesystem::path found =
        std::filesystem::temp_directory_path() / "zaro-picture-change-relink.mov";
    {
        std::ofstream{found, std::ios::binary} << "the picture";
    }

    SECTION("and undone with it") {
        auto built = edit::makeRelinkMedia(f.project, f.longMedia, found.string(), readNow());
        REQUIRE(built);
        f.stack.execute(f.project, std::move(*built));
        CHECK(longMedia(f).path == found.string());
        CHECK(longMedia(f).info.revision == media::kProbeRevision);
        CHECK(turn() == 0.0);

        f.stack.undo(f.project);
        CHECK(longMedia(f).path == "/media/long.mov");
        CHECK(longMedia(f).info.revision == 1);
        CHECK(turn() == 90.0);

        f.stack.redo(f.project);
        CHECK(turn() == 0.0);
    }
    SECTION("but only when the file was read") {
        auto built = edit::makeRelinkMedia(f.project, f.longMedia, found.string());
        REQUIRE(built);
        f.stack.execute(f.project, std::move(*built));
        CHECK(longMedia(f).info.revision == 1);
        CHECK(turn() == 90.0);
    }

    std::error_code ignored;
    std::filesystem::remove(found, ignored);
}
