// Delivering a graphic over nothing.
//
// A title, a lower third or a logo is handed over with its coverage intact, and
// the encoder used to drop it: every pixel format it chose was opaque, and the
// conversion went through an RGB buffer with no fourth component. An export of
// a lower third came back as a lower third on black, which looks like it worked
// and is discovered by whoever tries to key it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/render/ColorPipeline.h"
#include "zaro/core/render/RgbaImage.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

#include "Fixtures.h"

using namespace zaro;

namespace {

std::string scratch(const char* name) {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove(path);
    return path.string();
}

/// A frame that is half covered: opaque on the left, clear on the right. The
/// colour is premultiplied, as the compositor leaves it.
render::RgbaImage halfCovered(std::int32_t width, std::int32_t height) {
    render::RgbaImage image{width, height};
    for (std::int32_t y = 0; y < height; ++y) {
        render::Rgba* row = image.row(y);
        for (std::int32_t x = 0; x < width; ++x) {
            const bool solid = x < width / 2;
            row[x] =
                solid ? render::Rgba{0.8F, 0.2F, 0.2F, 1.0F} : render::Rgba{0.0F, 0.0F, 0.0F, 0.0F};
        }
    }
    return image;
}

}  // namespace

TEST_CASE("ProRes 4444 carries the coverage", "[alpha]") {
    const std::string path = scratch("zaro_alpha.mov");

    platform::ffmpeg::EncodeSettings settings;
    settings.path = path;
    settings.width = 64;
    settings.height = 32;
    settings.frameRate = time::rates::fps25;
    settings.videoCodec = "prores_ks";
    settings.includeAudio = false;
    settings.alpha = true;

    auto encoder = platform::ffmpeg::Encoder::open(settings);
    REQUIRE(encoder);
    const render::RgbaImage frame = halfCovered(64, 32);
    for (int i = 0; i < 4; ++i) {
        REQUIRE((*encoder)->writeVideo(frame));
    }
    REQUIRE((*encoder)->finish());

    REQUIRE(std::filesystem::exists(path));
    REQUIRE(std::filesystem::file_size(path) > 0);

    auto probed = platform::ffmpeg::probe(path);
    REQUIRE(probed);
    REQUIRE(probed->primaryVideo() != nullptr);
    CHECK(probed->primaryVideo()->codecName.find("prores") != std::string::npos);
    CHECK(probed->primaryVideo()->width == 64);

    // What actually says the coverage survived: the same export without the
    // flag lands on a different pixel format. If alpha were being dropped the
    // two files would be identical 4:2:2, which is precisely the failure this
    // guards -- an export that looks like it worked.
    const std::string opaquePath = scratch("zaro_alpha_compare.mov");
    platform::ffmpeg::EncodeSettings opaque = settings;
    opaque.path = opaquePath;
    opaque.alpha = false;
    auto second = platform::ffmpeg::Encoder::open(opaque);
    REQUIRE(second);
    for (int i = 0; i < 4; ++i) {
        REQUIRE((*second)->writeVideo(frame));
    }
    REQUIRE((*second)->finish());
    auto opaqueProbe = platform::ffmpeg::probe(opaquePath);
    REQUIRE(opaqueProbe);
    REQUIRE(opaqueProbe->primaryVideo() != nullptr);
    CHECK(opaqueProbe->primaryVideo()->pixelFormat != probed->primaryVideo()->pixelFormat);
    // And the opaque one is the 4:2:2 it always was, so the comparison above is
    // between a known format and something wider rather than between two
    // unknowns.
    CHECK(opaqueProbe->primaryVideo()->pixelFormat == media::PixelFormat::YUV422P10);

    std::filesystem::remove(opaquePath);
    std::filesystem::remove(path);
}

TEST_CASE("Asking a codec that cannot hold alpha is refused", "[alpha]") {
    // Refused rather than ignored. An export that silently composites a lower
    // third onto black looks like it worked, and the person who finds out is
    // the one who was given the file.
    const std::string path = scratch("zaro_alpha_refused.mp4");

    platform::ffmpeg::EncodeSettings settings;
    settings.path = path;
    settings.width = 64;
    settings.height = 32;
    settings.frameRate = time::rates::fps25;
    settings.videoCodec = "libx264";
    settings.includeAudio = false;
    settings.alpha = true;

    auto encoder = platform::ffmpeg::Encoder::open(settings);
    CHECK_FALSE(encoder);
    if (!encoder) {
        // And it says why, naming the codec, rather than failing generically.
        CHECK(encoder.error().toString().find("alpha") != std::string::npos);
    }
    std::filesystem::remove(path);
}

TEST_CASE("An export without alpha is unchanged", "[alpha]") {
    // The default path, which must not move: three components, an opaque pixel
    // format, and the same file it always wrote.
    const std::string path = scratch("zaro_opaque.mov");

    platform::ffmpeg::EncodeSettings settings;
    settings.path = path;
    settings.width = 64;
    settings.height = 32;
    settings.frameRate = time::rates::fps25;
    settings.videoCodec = "prores_ks";
    settings.includeAudio = false;

    auto encoder = platform::ffmpeg::Encoder::open(settings);
    REQUIRE(encoder);
    const render::RgbaImage frame = halfCovered(64, 32);
    for (int i = 0; i < 4; ++i) {
        REQUIRE((*encoder)->writeVideo(frame));
    }
    REQUIRE((*encoder)->finish());
    CHECK(std::filesystem::file_size(path) > 0);
    std::filesystem::remove(path);
}

// --- through the render -----------------------------------------------------

namespace {

/// Two white squares over nothing: one solid on the left, one half covered on
/// the right. A sequence of graphics alone, which is what a lower third or a
/// logo is when it is handed over.
struct OverNothing {
    model::Project project;
    model::SequenceId sequence;
    edit::CommandStack stack;

    OverNothing() {
        model::Sequence built{project.ids().next<model::SequenceTag>(), "Logo", time::rates::fps25};
        built.setSize(320, 240);
        sequence = built.id();
        const model::TrackId under = project.ids().next<model::TrackTag>();
        const model::TrackId over = project.ids().next<model::TrackTag>();
        built.addTrack(under, model::TrackKind::Video, "V1");
        built.addTrack(over, model::TrackKind::Video, "V2");
        project.addSequence(std::move(built));

        const time::TimeRange span{time::RationalTime{0, time::rates::fps25},
                                   time::RationalTime{5, time::rates::fps25}};
        place(under, -80.0, 1.0, span);
        place(over, 80.0, 0.5, span);
    }

    void place(model::TrackId track, double centreX, double coverage, const time::TimeRange& span) {
        model::Graphic square;
        square.kind = model::GraphicKind::Rectangle;
        square.width = 80.0;
        square.height = 80.0;
        square.centreX = centreX;
        square.alpha = coverage;
        auto added = edit::makeAddGraphic(project, {sequence, track}, square, span);
        REQUIRE(added);
        stack.execute(project, std::move(*added));
    }
};

std::filesystem::path freshFolder(const char* name) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / name;
    std::error_code code;
    std::filesystem::remove_all(folder, code);
    std::filesystem::create_directories(folder);
    return folder;
}

}  // namespace

TEST_CASE("A graphic over nothing renders clear around it, as a picture sequence",
          "[alpha][render]") {
    OverNothing world;
    const std::filesystem::path folder = freshFolder("zaro-alpha-pictures");

    platform::ffmpeg::RenderRequest request;
    request.outputPath = (folder / "logo_%04d.png").string();
    request.sequence = world.sequence;
    request.frameCount = 3;
    request.alpha = true;
    platform::ffmpeg::RenderSummary summary;
    REQUIRE(platform::ffmpeg::renderSequence(world.project, request, {}, {}, &summary).ok());
    CHECK(summary.framesEncoded == 3);

    auto decoder = platform::ffmpeg::openVideoDecoder(
        platform::ffmpeg::pictureFramePath(request.outputPath, 1));
    REQUIRE(decoder);
    auto frame = (*decoder)->nextFrame();
    REQUIRE(frame);
    REQUIRE(frame->format() == media::PixelFormat::RGBA8);
    const auto pixel = [&](std::int32_t x, std::int32_t y) {
        const std::uint8_t* at = frame->plane(0) +
                                 (static_cast<std::ptrdiff_t>(y) * frame->stride(0)) +
                                 (static_cast<std::ptrdiff_t>(x) * 4);
        return std::array<int, 4>{at[0], at[1], at[2], at[3]};
    };

    // Clear where nothing is: not black, which is what keying it would find.
    CHECK(pixel(5, 5)[3] == 0);
    CHECK(pixel(160, 120)[3] == 0);
    // The solid square is white and opaque.
    CHECK(pixel(80, 120) == std::array<int, 4>{255, 255, 255, 255});
    // The half-covered one is half coverage -- linear, so 128 rather than a
    // gamma's 188 -- and still white, because the colour is straight: a
    // premultiplied file would have it at half brightness and darken the edge
    // of everything laid over it.
    const auto half = pixel(240, 120);
    CHECK(std::abs(half[3] - 128) <= 1);
    CHECK(half[0] >= 254);

    // A TIFF sequence holds it the same way.
    const std::filesystem::path tiffFolder = freshFolder("zaro-alpha-pictures-tiff");
    request.outputPath = (tiffFolder / "logo_%04d.tiff").string();
    REQUIRE(platform::ffmpeg::renderSequence(world.project, request).ok());
    auto tiff = platform::ffmpeg::openVideoDecoder(
        platform::ffmpeg::pictureFramePath(request.outputPath, 1));
    REQUIRE(tiff);
    auto tiffFrame = (*tiff)->nextFrame();
    REQUIRE(tiffFrame);
    REQUIRE(tiffFrame->format() == media::PixelFormat::RGBA8);
    CHECK(tiffFrame->plane(0)[3] == 0);

    // Without asking, the same frames are opaque, as they always were.
    const std::filesystem::path opaqueFolder = freshFolder("zaro-alpha-pictures-opaque");
    request.outputPath = (opaqueFolder / "logo_%04d.png").string();
    request.alpha = false;
    REQUIRE(platform::ffmpeg::renderSequence(world.project, request).ok());
    auto opaque = platform::ffmpeg::openVideoDecoder(
        platform::ffmpeg::pictureFramePath(request.outputPath, 1));
    REQUIRE(opaque);
    auto opaqueFrame = (*opaque)->nextFrame();
    REQUIRE(opaqueFrame);
    REQUIRE(opaqueFrame->format() == media::PixelFormat::RGB24);
    // And opaque is over black: the half-covered square is the grey that a
    // black solid under it would make, not the white it is with its alpha.
    render::RgbaImage greyImage{1, 1};
    greyImage.row(0)[0] = render::Rgba{0.5F, 0.5F, 0.5F, 1.0F};
    std::array<std::uint8_t, 3> grey{};
    REQUIRE(render::toDisplayRgb24(greyImage, grey.data(), 3));
    const std::uint8_t* overBlack = opaqueFrame->plane(0) +
                                    (static_cast<std::ptrdiff_t>(120) * opaqueFrame->stride(0)) +
                                    (static_cast<std::ptrdiff_t>(240) * 3);
    CHECK(std::abs(static_cast<int>(overBlack[0]) - static_cast<int>(grey[0])) <= 1);
    CHECK(std::abs(static_cast<int>(overBlack[1]) - static_cast<int>(grey[1])) <= 1);

    std::error_code code;
    std::filesystem::remove_all(folder, code);
    std::filesystem::remove_all(opaqueFolder, code);
    std::filesystem::remove_all(tiffFolder, code);
}

TEST_CASE("A graphic over nothing renders as ProRes 4444", "[alpha][render]") {
    OverNothing world;
    platform::ffmpeg::RenderRequest request;
    request.outputPath = scratch("zaro-alpha-render.mov");
    request.sequence = world.sequence;
    request.frameCount = 3;
    request.alpha = true;
    request.includeAudio = false;
    REQUIRE(platform::ffmpeg::renderSequence(world.project, request).ok());

    // The format says the coverage is in it, as the encoder-level test above
    // establishes: anything but the 4:2:2 an opaque ProRes is.
    auto probed = platform::ffmpeg::probe(request.outputPath);
    REQUIRE(probed);
    REQUIRE(probed->primaryVideo() != nullptr);
    CHECK(probed->primaryVideo()->codecName == "prores");
    CHECK(probed->primaryVideo()->pixelFormat != media::PixelFormat::YUV422P10);
    std::filesystem::remove(request.outputPath);
}

TEST_CASE("A render that cannot hold transparency is refused when it is asked for",
          "[alpha][render]") {
    OverNothing world;
    const std::filesystem::path folder = freshFolder("zaro-alpha-refused");
    platform::ffmpeg::RenderRequest request;
    request.sequence = world.sequence;
    request.frameCount = 3;
    request.alpha = true;

    // A JPEG has nowhere to put it, and neither has H.264. Each says so,
    // naming what was asked of it.
    request.outputPath = (folder / "logo_%04d.jpg").string();
    const Status jpeg = platform::ffmpeg::renderSequence(world.project, request);
    REQUIRE_FALSE(jpeg.ok());
    CHECK(jpeg.error().toString().find("alpha") != std::string::npos);

    request.outputPath = (folder / "logo.mp4").string();
    const Status movie = platform::ffmpeg::renderSequence(world.project, request);
    REQUIRE_FALSE(movie.ok());
    CHECK(movie.error().toString().find("libx264") != std::string::npos);

    std::size_t written = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder)) {
        ++written;
    }
    CHECK(written == 0);
    std::error_code code;
    std::filesystem::remove_all(folder, code);
}

TEST_CASE("A picture kept transparent is drawn, never copied", "[alpha][render][smartexport]") {
    // One untouched cut of a ProRes file, which is exactly what smart rendering
    // copies -- and its packets are opaque 4:2:2, so a copy into a delivery
    // asked to be clear would be a file that looks like it worked.
    ZARO_REQUIRE_FIXTURE("ladder_prores.mov");
    auto probed = platform::ffmpeg::probe(zaro::testing::fixture("ladder_prores.mov"));
    REQUIRE(probed);
    REQUIRE(probed->primaryVideo() != nullptr);
    const media::VideoStreamInfo& video = *probed->primaryVideo();

    model::Project project;
    model::MediaRef ref;
    ref.id = project.ids().next<model::MediaRefTag>();
    ref.path = zaro::testing::fixture("ladder_prores.mov");
    ref.name = "ladder";
    ref.info = *probed;
    const model::MediaRefId media = project.addMedia(ref);
    model::Sequence sequence{project.ids().next<model::SequenceTag>(), "Copy", video.frameRate};
    sequence.setSize(video.width, video.height);
    const model::SequenceId sequenceId = sequence.id();
    const model::TrackId track = project.ids().next<model::TrackTag>();
    sequence.addTrack(track, model::TrackKind::Video, "V1");
    model::Clip clip;
    clip.id = project.ids().next<model::ClipTag>();
    clip.source = media;
    clip.timelineRange = time::TimeRange{time::RationalTime{0, video.frameRate},
                                         time::RationalTime{20, video.frameRate}};
    clip.sourceRange = clip.timelineRange;
    sequence.findTrack(track)->insert(std::move(clip));
    project.addSequence(std::move(sequence));

    platform::ffmpeg::RenderRequest request;
    request.outputPath = scratch("zaro-alpha-copy.mov");
    request.sequence = sequenceId;
    request.frameCount = 20;
    request.includeAudio = false;

    platform::ffmpeg::RenderSummary copied;
    REQUIRE(platform::ffmpeg::renderSequence(project, request, {}, {}, &copied).ok());
    INFO(copied.copyReason);
    REQUIRE(copied.copied);

    request.alpha = true;
    platform::ffmpeg::RenderSummary drawn;
    REQUIRE(platform::ffmpeg::renderSequence(project, request, {}, {}, &drawn).ok());
    CHECK_FALSE(drawn.copied);
    CHECK(drawn.copyReason == "a picture kept transparent is drawn, never copied");
    std::filesystem::remove(request.outputPath);
}
