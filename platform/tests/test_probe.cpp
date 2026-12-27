#include <catch2/catch_test_macros.hpp>

#include "zaro/core/model/Project.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"

#include "Fixtures.h"

using namespace zaro;
using zaro::testing::fixture;

TEST_CASE("Probe reads basic structure", "[media][probe]") {
    ZARO_REQUIRE_FIXTURE("ladder_prores.mov");

    const auto probed = platform::ffmpeg::probe(fixture("ladder_prores.mov"));
    REQUIRE(probed);
    const media::VideoStreamInfo* video = probed->primaryVideo();
    REQUIRE(video != nullptr);

    CHECK(video->codecName == "prores");
    CHECK(video->width == 320);
    CHECK(video->height == 240);
    CHECK(video->frameRate == time::rates::fps25);
    CHECK(video->pixelFormat == media::PixelFormat::YUV422P10);
    CHECK_FALSE(video->isVariableFrameRate);
}

TEST_CASE("Probe reads drop-frame start timecode", "[media][probe][timecode]") {
    ZARO_REQUIRE_FIXTURE("pattern_2997df.mov");

    const auto probed = platform::ffmpeg::probe(fixture("pattern_2997df.mov"));
    REQUIRE(probed);
    const media::VideoStreamInfo* video = probed->primaryVideo();
    REQUIRE(video != nullptr);

    CHECK(video->frameRate == time::rates::fps29_97);

    REQUIRE(video->startTimecode.has_value());
    CHECK(video->startTimecode->dropFrame);
    CHECK(video->startTimecode->hours == 1);
    CHECK(video->startTimecode->toString() == "01:00:00;00");

    // And it converts to the frame index our own timecode code says it should.
    const auto asFrames = time::framesFromTimecode(*video->startTimecode, video->frameRate);
    REQUIRE(asFrames.has_value());
    CHECK(*asFrames == 107892);
}

TEST_CASE("Probe finds audio alongside video", "[media][probe]") {
    ZARO_REQUIRE_FIXTURE("sync_click_flash.mov");

    const auto probed = platform::ffmpeg::probe(fixture("sync_click_flash.mov"));
    REQUIRE(probed);
    REQUIRE(probed->primaryVideo() != nullptr);

    const media::AudioStreamInfo* audio = probed->primaryAudio();
    REQUIRE(audio != nullptr);
    CHECK(audio->sampleRate == time::rates::hz48000);
    CHECK(audio->channelCount == 1);
    CHECK(audio->duration.toDouble() > 9.0);
}

TEST_CASE("Probe flags variable frame rate footage", "[media][probe][vfr]") {
    ZARO_REQUIRE_FIXTURE("vfr_sample.mp4");

    const auto probed = platform::ffmpeg::probe(fixture("vfr_sample.mp4"));
    REQUIRE(probed);
    const media::VideoStreamInfo* video = probed->primaryVideo();
    REQUIRE(video != nullptr);

    // The container's nominal rate and the observed average disagree, which is
    // the only hint available before conforming.
    INFO("nominal " << video->frameRate.toString() << ", average "
                    << video->averageFrameRate.toString());
    CHECK(video->isVariableFrameRate);
}

TEST_CASE("Probe tags colour, marking what it had to infer", "[media][probe][color]") {
    ZARO_REQUIRE_FIXTURE("ladder_h264.mp4");

    const auto probed = platform::ffmpeg::probe(fixture("ladder_h264.mp4"));
    REQUIRE(probed);
    const media::VideoStreamInfo* video = probed->primaryVideo();
    REQUIRE(video != nullptr);

    // Whatever the file did or did not declare, what comes out is complete.
    CHECK(video->color.isFullyTagged());
    // 320x240 is SD-shaped, so an untagged file resolves to BT.601.
    if (video->colorWasGuessed) {
        CHECK(video->color.matrix == media::ColorMatrix::BT601);
        CHECK(video->color.range == media::ColorRange::Limited);
    }
}

TEST_CASE("Probe reports audio-only files without a video stream", "[media][probe]") {
    ZARO_REQUIRE_FIXTURE("tone_48k.wav");

    const auto probed = platform::ffmpeg::probe(fixture("tone_48k.wav"));
    REQUIRE(probed);
    CHECK(probed->videoStreams.empty());
    REQUIRE(probed->primaryAudio() != nullptr);
    CHECK(probed->primaryAudio()->channelCount == 2);
    CHECK(probed->primaryAudio()->sampleRate == time::rates::hz48000);
}

TEST_CASE("Probe fails cleanly on nonsense", "[media][probe]") {
    SECTION("a file that does not exist") {
        const auto probed = platform::ffmpeg::probe("/nonexistent/path/to/nothing.mov");
        REQUIRE_FALSE(probed);
        CHECK(probed.error().code() == ErrorCode::NotFound);
    }

    SECTION("a file that is not media") {
        const auto probed = platform::ffmpeg::probe(__FILE__);
        REQUIRE_FALSE(probed);
    }
}

namespace {

/// A media as a project saved before pixel aspect and rotation were kept
/// reads back: the file's size and the rest, square, upright and revision 1.
model::MediaRefId addAsSavedLongAgo(model::Project& project, const std::string& path) {
    model::MediaRef ref;
    ref.id = project.ids().next<model::MediaRefTag>();
    ref.path = path;
    auto probed = platform::ffmpeg::probe(path);
    REQUIRE(probed);
    ref.info = *probed;
    ref.info.revision = 1;
    for (media::VideoStreamInfo& video : ref.info.videoStreams) {
        video.pixelAspect = time::Rational{1, 1};
        video.rotationDegrees = 0;
    }
    return project.addMedia(ref);
}

const media::VideoStreamInfo& pictureOf(const model::Project& project, model::MediaRefId id) {
    const model::MediaRef* ref = project.findMedia(id);
    REQUIRE(ref != nullptr);
    REQUIRE(ref->info.primaryVideo() != nullptr);
    return *ref->info.primaryVideo();
}

}  // namespace

TEST_CASE("An old project's probes are caught up with what its files say",
          "[media][probe][rotation][aspect]") {
    // A project is never probed again on opening, so one saved before pixel
    // aspect and rotation were kept said for good that a phone's portrait clip
    // was landscape and HDV was 4:3 -- in its filmstrips, its proxies, and a
    // smart render that copied a portrait file whole into a landscape export.
    ZARO_REQUIRE_FIXTURE("rotated_texture.mp4");
    ZARO_REQUIRE_FIXTURE("anamorphic_texture.mov");
    ZARO_REQUIRE_FIXTURE("tone_48k.wav");
    model::Project project;
    const model::MediaRefId portrait = addAsSavedLongAgo(project, fixture("rotated_texture.mp4"));
    const model::MediaRefId hdv = addAsSavedLongAgo(project, fixture("anamorphic_texture.mov"));
    const model::MediaRefId sound = addAsSavedLongAgo(project, fixture("tone_48k.wav"));

    SECTION("a file still there is read again for what was never recorded") {
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 2);
        CHECK(pictureOf(project, portrait).rotationDegrees == 90);
        CHECK(pictureOf(project, portrait).displayWidth() == 180);
        CHECK(pictureOf(project, hdv).pixelAspect == time::Rational{4, 3});
        CHECK(project.findMedia(portrait)->info.revision == media::kProbeRevision);
        // Sound has no picture to catch up, and is marked current unread.
        CHECK(project.findMedia(sound)->info.revision == media::kProbeRevision);
        // Once only: a second pass has nothing left to do.
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 0);
    }
    SECTION("a file that is not there is left as it was, to be tried again") {
        model::MediaRef& gone = project.mediaMutable().front();
        gone.path = fixture("rotated_texture.mp4") + ".gone";
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 1);
        CHECK(pictureOf(project, portrait).rotationDegrees == 0);
        CHECK(project.findMedia(portrait)->info.revision == 1);
    }
    SECTION("so is one that is no longer the size it was, so not the same file") {
        project.mediaMutable().front().info.videoStreams.front().width = 1920;
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 1);
        CHECK(pictureOf(project, portrait).rotationDegrees == 0);
        CHECK(project.findMedia(portrait)->info.revision == 1);
    }
    SECTION("and a probe that already records everything is believed") {
        // Upright in the project, which says it checked: not opened again.
        project.mediaMutable().front().info.revision = media::kProbeRevision;
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 1);
        CHECK(pictureOf(project, portrait).rotationDegrees == 0);
    }
}

TEST_CASE("An old project's clips stay on the picture they were set up against",
          "[media][probe][rotation][aspect]") {
    // The build that saved it drew the stored pixels, so a portrait clip
    // somebody stood up by hand, and HDV they widened by hand, were right only
    // with those corrections. Drawn right now, the corrections are given back
    // rather than applied a second time.
    ZARO_REQUIRE_FIXTURE("rotated_texture.mp4");
    ZARO_REQUIRE_FIXTURE("anamorphic_texture.mov");
    model::Project project;
    const model::MediaRefId portrait = addAsSavedLongAgo(project, fixture("rotated_texture.mp4"));
    const model::MediaRefId hdv = addAsSavedLongAgo(project, fixture("anamorphic_texture.mov"));

    const time::Rational rate = time::rates::fps25;
    model::Sequence sequence{project.ids().next<model::SequenceTag>(), "Sequence 01", rate};
    const model::TrackId v1 = project.ids().next<model::TrackTag>();
    sequence.addTrack(v1, model::TrackKind::Video, "V1");
    const auto clipOf = [&](model::MediaRefId media, std::int64_t start) {
        model::Clip clip;
        clip.id = project.ids().next<model::ClipTag>();
        clip.source = media;
        clip.sourceRange =
            time::TimeRange{time::RationalTime{0, rate}, time::RationalTime{10, rate}};
        clip.timelineRange =
            time::TimeRange{time::RationalTime{start, rate}, time::RationalTime{10, rate}};
        return clip;
    };
    model::Clip stoodUp = clipOf(portrait, 0);
    stoodUp.transform.rotationDegrees = 90.0;
    stoodUp.transform.scaleX = 0.5625;
    stoodUp.transform.scaleY = 0.5625;
    model::Clip leftDown = clipOf(portrait, 10);
    leftDown.transform.cropLeft = 10.0;
    model::Clip widened = clipOf(hdv, 20);
    widened.transform.scaleX = 1.3333;
    const model::ClipId stoodUpId = stoodUp.id;
    const model::ClipId leftDownId = leftDown.id;
    const model::ClipId widenedId = widened.id;
    model::Track& track = *sequence.findTrack(v1);
    track.insert(stoodUp);
    track.insert(leftDown);
    track.insert(widened);
    const model::SequenceId sequenceId = project.addSequence(std::move(sequence));
    const auto clip = [&](model::ClipId id) -> const model::Clip& {
        const model::Clip* found = project.findSequence(sequenceId)->findTrack(v1)->find(id);
        REQUIRE(found != nullptr);
        return *found;
    };

    SECTION("a file read again carries its clips over") {
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 2);
        CHECK(clip(stoodUpId).transform.rotationDegrees == 0.0);
        CHECK(clip(stoodUpId).transform.scaleX == 0.5625);
        // Left on its side, it is stood up, and its crop goes with the edge.
        CHECK(clip(leftDownId).transform.cropLeft == 0.0);
        CHECK(clip(leftDownId).transform.cropTop == 10.0);
        CHECK(clip(widenedId).transform.scaleX < 1.001);
        CHECK(clip(widenedId).transform.scaleX > 0.999);
        // Once: the project now says its probes are current.
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 0);
        CHECK(clip(stoodUpId).transform.rotationDegrees == 0.0);
    }
    SECTION("a file not there leaves its clips as they were, for the next time") {
        project.mediaMutable().front().path = fixture("rotated_texture.mp4") + ".gone";
        CHECK(platform::ffmpeg::catchUpSavedProbes(project) == 1);
        CHECK(clip(stoodUpId).transform.rotationDegrees == 90.0);
        CHECK(clip(leftDownId).transform.cropLeft == 10.0);
    }
}
