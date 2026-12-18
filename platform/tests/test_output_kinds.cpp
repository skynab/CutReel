// What a render can make: a movie, a picture per frame, or the sound alone.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

#include "Fixtures.h"

using namespace zaro;
using platform::ffmpeg::OutputKind;
using zaro::testing::fixture;

namespace {

/// A sequence with one clip of `file` on a picture track and, when the file
/// has any, its sound on a sound track.
struct Renderable {
    model::Project project;
    model::SequenceId sequence;
    bool ok{false};
};

Renderable buildProject(const std::string& file) {
    Renderable out;
    auto probed = platform::ffmpeg::probe(fixture(file));
    if (!probed) {
        return out;
    }
    model::MediaRef ref;
    ref.id = out.project.ids().next<model::MediaRefTag>();
    ref.path = fixture(file);
    ref.name = file;
    ref.info = *probed;
    const auto mediaId = out.project.addMedia(ref);

    const media::VideoStreamInfo* video = probed->primaryVideo();
    const time::Rational rate = video != nullptr ? video->frameRate : time::rates::fps25;
    model::Sequence sequence{out.project.ids().next<model::SequenceTag>(), "Kinds", rate};
    sequence.setSize(video != nullptr ? video->width : 320, video != nullptr ? video->height : 240);
    out.sequence = sequence.id();
    sequence.addTrack(out.project.ids().next<model::TrackTag>(), model::TrackKind::Video, "V1");
    sequence.addTrack(out.project.ids().next<model::TrackTag>(), model::TrackKind::Audio, "A1");

    model::Clip clip;
    clip.source = mediaId;
    clip.name = file;
    const auto length = time::RationalTime::fromSeconds(probed->duration, rate);
    clip.sourceRange = time::TimeRange{time::RationalTime{0, rate}, length};
    clip.timelineRange = time::TimeRange{time::RationalTime{0, rate}, length};
    if (video != nullptr) {
        clip.id = out.project.ids().next<model::ClipTag>();
        sequence.tracksMutable(model::TrackKind::Video).front().insert(clip);
    }
    if (probed->primaryAudio() != nullptr) {
        clip.id = out.project.ids().next<model::ClipTag>();
        sequence.tracksMutable(model::TrackKind::Audio).front().insert(clip);
    }
    out.project.addSequence(std::move(sequence));
    out.ok = true;
    return out;
}

/// A fresh, empty folder of the scratch directory.
std::filesystem::path freshFolder(const char* name) {
    const std::filesystem::path folder = std::filesystem::path{ZARO_SCRATCH_DIR} / name;
    std::error_code code;
    std::filesystem::remove_all(folder, code);
    std::filesystem::create_directories(folder);
    return folder;
}

std::size_t filesIn(const std::filesystem::path& folder) {
    std::size_t count = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder)) {
        ++count;
    }
    return count;
}

}  // namespace

TEST_CASE("A file's name says what a render makes of it", "[render][export][kinds]") {
    CHECK(*platform::ffmpeg::outputKindFor("cut.mov") == OutputKind::Movie);
    CHECK(*platform::ffmpeg::outputKindFor("cut.mp4") == OutputKind::Movie);
    CHECK(*platform::ffmpeg::outputKindFor("mix.wav") == OutputKind::Sound);
    CHECK(*platform::ffmpeg::outputKindFor("mix.aif") == OutputKind::Sound);
    CHECK(*platform::ffmpeg::outputKindFor("mix.flac") == OutputKind::Sound);
    CHECK(*platform::ffmpeg::outputKindFor("mix.mp3") == OutputKind::Sound);
    CHECK(*platform::ffmpeg::outputKindFor("shot_%06d.png") == OutputKind::Pictures);
    CHECK(*platform::ffmpeg::outputKindFor("shot_%06d.tif") == OutputKind::Pictures);
    // A picture with no frame number would be one file written over once a
    // frame, or an animated PNG: refused rather than either.
    CHECK_FALSE(platform::ffmpeg::outputKindFor("still.png"));
    CHECK_FALSE(platform::ffmpeg::outputKindFor("cut.nothing-goes-by-this"));
    CHECK(platform::ffmpeg::pictureFramePath("shot_%06d.png", 42) == "shot_000042.png");
}

TEST_CASE("A sequence renders as a picture per frame, numbered as on the timeline",
          "[render][export][kinds]") {
    ZARO_REQUIRE_FIXTURE("shaky_texture.mov");
    Renderable renderable = buildProject("shaky_texture.mov");
    REQUIRE(renderable.ok);
    const std::filesystem::path folder = freshFolder("render-pictures");

    platform::ffmpeg::RenderRequest request;
    request.outputPath = (folder / "shot_%06d.png").string();
    request.sequence = renderable.sequence;
    request.startFrame = 10;
    request.frameCount = 5;
    platform::ffmpeg::RenderSummary summary;
    REQUIRE(platform::ffmpeg::renderSequence(renderable.project, request, {}, {}, &summary).ok());

    // Frames 10 to 14 of the sequence, under their own numbers, and nothing
    // else: no sound has anywhere to go.
    CHECK(filesIn(folder) == 5);
    for (std::int64_t frame = 10; frame < 15; ++frame) {
        CHECK(
            std::filesystem::exists(platform::ffmpeg::pictureFramePath(request.outputPath, frame)));
    }
    CHECK(summary.framesEncoded == 5);
    CHECK(summary.audioSamplesWritten == 0);
    CHECK_FALSE(summary.copied);

    const auto probed =
        platform::ffmpeg::probe(platform::ffmpeg::pictureFramePath(request.outputPath, 12));
    REQUIRE(probed);
    REQUIRE(probed->primaryVideo() != nullptr);
    CHECK(probed->primaryVideo()->width == 320);
    CHECK(probed->primaryVideo()->height == 240);

    // Full range, as a picture file is read: the texture's darkest and
    // brightest reach the ends of the scale. Squeezed into video's 16 to 235,
    // as a movie is, every black would arrive as a dark grey.
    auto decoder = platform::ffmpeg::openVideoDecoder(
        platform::ffmpeg::pictureFramePath(request.outputPath, 12));
    REQUIRE(decoder);
    auto frame = (*decoder)->nextFrame();
    REQUIRE(frame);
    REQUIRE(frame->format() == media::PixelFormat::RGB24);
    int darkest = 255;
    int brightest = 0;
    for (std::int32_t y = 0; y < frame->height(); ++y) {
        const std::uint8_t* row =
            frame->plane(0) + static_cast<std::ptrdiff_t>(y) * frame->stride(0);
        for (std::int32_t x = 0; x < frame->width() * 3; ++x) {
            darkest = std::min<int>(darkest, row[x]);
            brightest = std::max<int>(brightest, row[x]);
        }
    }
    CHECK(darkest < 10);
    CHECK(brightest > 245);
}

TEST_CASE("A JPEG sequence is full range too", "[render][export][kinds]") {
    // A JPEG is the one picture file that is Y'CbCr rather than RGB, and it
    // is full-range Y'CbCr: converted as a movie's limited range is, its
    // blacks come out grey and its whites dull.
    ZARO_REQUIRE_FIXTURE("shaky_texture.mov");
    Renderable renderable = buildProject("shaky_texture.mov");
    REQUIRE(renderable.ok);
    const std::filesystem::path folder = freshFolder("render-jpeg");

    platform::ffmpeg::RenderRequest request;
    request.outputPath = (folder / "shot_%04d.jpg").string();
    request.sequence = renderable.sequence;
    request.startFrame = 12;
    request.frameCount = 1;
    REQUIRE(platform::ffmpeg::renderSequence(renderable.project, request).ok());

    auto decoder = platform::ffmpeg::openVideoDecoder(
        platform::ffmpeg::pictureFramePath(request.outputPath, 12));
    REQUIRE(decoder);
    auto frame = (*decoder)->nextFrame();
    REQUIRE(frame);
    // Luma, whichever layout the decoder hands back it in: the first plane.
    int darkest = 255;
    int brightest = 0;
    for (std::int32_t y = 0; y < frame->height(); ++y) {
        const std::uint8_t* row =
            frame->plane(0) + static_cast<std::ptrdiff_t>(y) * frame->stride(0);
        for (std::int32_t x = 0; x < frame->width(); ++x) {
            darkest = std::min<int>(darkest, row[x]);
            brightest = std::max<int>(brightest, row[x]);
        }
    }
    CHECK(darkest < 12);
    CHECK(brightest > 243);
}

TEST_CASE("A sequence renders as its sound alone", "[render][export][kinds]") {
    ZARO_REQUIRE_FIXTURE("sync_click_flash.mov");
    Renderable renderable = buildProject("sync_click_flash.mov");
    REQUIRE(renderable.ok);
    const std::filesystem::path folder = freshFolder("render-sound");

    platform::ffmpeg::RenderRequest request;
    request.outputPath = (folder / "mix.wav").string();
    request.sequence = renderable.sequence;
    request.frameCount = 50;
    platform::ffmpeg::RenderSummary summary;
    REQUIRE(platform::ffmpeg::renderSequence(renderable.project, request, {}, {}, &summary).ok());

    // Not a picture drawn, and not copied either, though the cut is one
    // untouched piece of a file: a copy would be the movie, not its sound.
    CHECK(summary.framesEncoded == 0);
    CHECK_FALSE(summary.copied);
    CHECK(summary.audioSamplesExpected > 0);
    CHECK(summary.audioSamplesWritten == summary.audioSamplesExpected);

    const auto probed = platform::ffmpeg::probe(request.outputPath);
    REQUIRE(probed);
    CHECK(probed->primaryVideo() == nullptr);
    REQUIRE(probed->primaryAudio() != nullptr);
    CHECK(probed->primaryAudio()->sampleRate == time::rates::hz48000);
}

TEST_CASE("A render to nothing it can make is refused, and writes nothing",
          "[render][export][kinds]") {
    ZARO_REQUIRE_FIXTURE("sync_click_flash.mov");
    Renderable renderable = buildProject("sync_click_flash.mov");
    REQUIRE(renderable.ok);
    const std::filesystem::path folder = freshFolder("render-refused");

    platform::ffmpeg::RenderRequest request;
    request.sequence = renderable.sequence;
    request.frameCount = 10;

    // Sound alone with the sound turned off would be an empty file.
    request.outputPath = (folder / "mix.wav").string();
    request.includeAudio = false;
    CHECK_FALSE(platform::ffmpeg::renderSequence(renderable.project, request).ok());

    // A picture with no frame number to write each frame under.
    request.outputPath = (folder / "still.png").string();
    request.includeAudio = true;
    CHECK_FALSE(platform::ffmpeg::renderSequence(renderable.project, request).ok());

    CHECK(filesIn(folder) == 0);
}
