#include <cmath>
#include <cstdint>
#include <filesystem>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

#include "Fixtures.h"

using namespace zaro;
using zaro::testing::fixture;

namespace {

std::string scratch(const char* name) {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove(path);
    return path.string();
}

}  // namespace

TEST_CASE("a proxy has the same rate and the same number of frames", "[proxy]") {
    ZARO_REQUIRE_FIXTURE("shaky_texture.mov");
    const std::string source = fixture("shaky_texture.mov");
    const std::string destination = scratch("zaro-proxy-frames.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = source;
    settings.destination = destination;
    settings.width = 160;

    auto made = platform::ffmpeg::makeProxy(settings);
    REQUIRE(made);
    CHECK(made->width == 160);
    CHECK(made->height == 120);  // the source is 320x240

    auto original = platform::ffmpeg::probe(source);
    auto proxy = platform::ffmpeg::probe(destination);
    REQUIRE(original);
    REQUIRE(proxy);
    const media::VideoStreamInfo* was = original->primaryVideo();
    const media::VideoStreamInfo* now = proxy->primaryVideo();
    REQUIRE(was != nullptr);
    REQUIRE(now != nullptr);

    // The whole contract of a proxy: same rate, same length. A proxy one frame
    // short would silently retime every cut made against it.
    CHECK(now->frameRate == was->frameRate);
    CHECK(now->durationInFrames().frames() == was->durationInFrames().frames());
    CHECK(made->frames == was->durationInFrames().frames());
    CHECK(now->width == 160);
    CHECK(now->height == 120);

    std::filesystem::remove(destination);
}

TEST_CASE("a proxy is smaller than what it stands in for", "[proxy]") {
    ZARO_REQUIRE_FIXTURE("shaky_texture.mov");
    const std::string destination = scratch("zaro-proxy-size.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = fixture("shaky_texture.mov");
    settings.destination = destination;
    settings.width = 160;
    // No codec named: the default has to be one that makes a *smaller* file,
    // which the container's own default for .mov is not.
    auto made = platform::ffmpeg::makeProxy(settings);
    REQUIRE(made);
    CHECK(made->proxyBytes > 0);
    CHECK(made->proxyBytes < made->sourceBytes);

    std::filesystem::remove(destination);
}

TEST_CASE("a proxy carries the picture, not a blank frame", "[proxy]") {
    ZARO_REQUIRE_FIXTURE("shaky_texture.mov");
    const std::string destination = scratch("zaro-proxy-picture.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = fixture("shaky_texture.mov");
    settings.destination = destination;
    settings.width = 160;
    REQUIRE(platform::ffmpeg::makeProxy(settings));

    // Decoded through the same path everything else uses, and compared against
    // the original at the same moment: a proxy that encoded grey would pass a
    // size check and fail here.
    const auto meanOf = [](const std::string& path, double& spread) {
        model::Project project;
        model::MediaRef ref;
        ref.id = project.ids().next<model::MediaRefTag>();
        ref.path = path;
        auto probed = platform::ffmpeg::probe(path);
        REQUIRE(probed);
        ref.info = *probed;
        const auto id = project.addMedia(ref);

        auto source = platform::ffmpeg::ProjectMediaSource::open(project);
        REQUIRE(source);
        auto frame = (*source)->imageFor(id, time::RationalTime{4, time::rates::fps25});
        REQUIRE(frame);
        double sum = 0.0;
        double squares = 0.0;
        const auto count = static_cast<double>((*frame)->width() * (*frame)->height());
        for (std::int32_t y = 0; y < (*frame)->height(); ++y) {
            const render::Rgba* row = (*frame)->row(y);
            for (std::int32_t x = 0; x < (*frame)->width(); ++x) {
                sum += static_cast<double>(row[x].g);
                squares += static_cast<double>(row[x].g) * static_cast<double>(row[x].g);
            }
        }
        const double mean = sum / count;
        spread = std::sqrt(std::max(0.0, (squares / count) - (mean * mean)));
        return mean;
    };

    double originalSpread = 0.0;
    double proxySpread = 0.0;
    const double originalMean = meanOf(fixture("shaky_texture.mov"), originalSpread);
    const double proxyMean = meanOf(destination, proxySpread);

    CHECK(proxyMean == Catch::Approx(originalMean).margin(0.05));
    // Detail survives the scale: a flat frame would have no spread at all, and
    // a badly resampled one would have noticeably less.
    CHECK(originalSpread > 0.05);
    CHECK(proxySpread > originalSpread * 0.6);

    std::filesystem::remove(destination);
}

TEST_CASE("a proxy is drawn at the size of what it stands in for", "[proxy]") {
    // The bug this guards: a proxy was handed out at its own pixel size, so a
    // stand-in a third as wide filled a ninth of the frame -- 1080p previewed
    // at half its width on the default proxy, 4K at a quarter -- and a
    // transform or a mask set while proxies were on was placed against the
    // wrong picture. A proxy changes how many pixels there are, never how big
    // the picture is.
    ZARO_REQUIRE_FIXTURE("shaky_texture.mov");
    const std::string source = fixture("shaky_texture.mov");
    const std::string destination = scratch("zaro-proxy-drawn-size.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = source;
    settings.destination = destination;
    settings.width = 96;
    REQUIRE(platform::ffmpeg::makeProxy(settings));

    model::Project project;
    model::MediaRef ref;
    ref.id = project.ids().next<model::MediaRefTag>();
    ref.path = source;
    ref.proxyPath = destination;
    auto probed = platform::ffmpeg::probe(source);
    REQUIRE(probed);
    ref.info = *probed;
    const auto id = project.addMedia(ref);
    const time::RationalTime at{4, time::rates::fps25};

    {
        project.setUsingProxies(true);
        auto opened = platform::ffmpeg::ProjectMediaSource::open(project);
        REQUIRE(opened);

        // The GPU's frame: the proxy's own pixels, which is the point of a
        // proxy, told the size it stands for, which is where it is drawn.
        auto frame = (*opened)->sourceFrameFor(id, at);
        REQUIRE(frame);
        CHECK((*frame)->width() == 96);
        CHECK((*frame)->height() == 72);
        CHECK((*frame)->displayWidth() == 320);
        CHECK((*frame)->displayHeight() == 240);

        // The CPU's frame, which the scopes, the comparison and the trackers
        // all measure in pixels: brought up to the original's size, so a
        // tracked point or a reframe lands where it would on the original.
        auto image = (*opened)->imageFor(id, at);
        REQUIRE(image);
        CHECK((*image)->width() == 320);
        CHECK((*image)->height() == 240);
    }
    {
        // And nothing changes for the original itself.
        project.setUsingProxies(false);
        auto opened = platform::ffmpeg::ProjectMediaSource::open(project);
        REQUIRE(opened);
        auto frame = (*opened)->sourceFrameFor(id, at);
        REQUIRE(frame);
        CHECK((*frame)->width() == 320);
        CHECK((*frame)->displayWidth() == 320);
        CHECK((*frame)->displayHeight() == 240);
    }

    std::filesystem::remove(destination);
}

namespace {

/// A project holding one media, probed, with a proxy if one is named.
struct OneMedia {
    model::Project project;
    model::MediaRefId id;
    media::VideoStreamInfo video;

    explicit OneMedia(const std::string& path, const std::string& proxy = {}) {
        model::MediaRef ref;
        ref.id = project.ids().next<model::MediaRefTag>();
        ref.path = path;
        ref.proxyPath = proxy;
        auto probed = platform::ffmpeg::probe(path);
        REQUIRE(probed);
        REQUIRE(probed->primaryVideo() != nullptr);
        video = *probed->primaryVideo();
        ref.info = *probed;
        id = project.addMedia(ref);
        project.setUsingProxies(!proxy.empty());
    }
};

}  // namespace

TEST_CASE("an anamorphic clip is read at the shape of its picture", "[aspect]") {
    // 240x180 stored in pixels 4/3 as wide as they are tall: a 320x180
    // picture, the way HDV stores 1920x1080 in 1440x1080. Drawn the shape of
    // its storage it is squeezed to 4:3, which is what every renderer did.
    ZARO_REQUIRE_FIXTURE("anamorphic_texture.mov");
    OneMedia one{fixture("anamorphic_texture.mov")};
    CHECK(one.video.width == 240);
    CHECK(one.video.pixelAspect == time::Rational{4, 3});
    CHECK(one.video.displayWidth() == 320);
    CHECK(one.video.displayHeight() == 180);

    auto opened = platform::ffmpeg::ProjectMediaSource::open(one.project);
    REQUIRE(opened);
    const time::RationalTime at{4, time::rates::fps25};

    // The GPU's frame: the stored pixels, which it converts as they are, and
    // the picture's size to draw them at.
    auto frame = (*opened)->sourceFrameFor(one.id, at);
    REQUIRE(frame);
    CHECK((*frame)->width() == 240);
    CHECK((*frame)->displayWidth() == 320);
    CHECK((*frame)->displayHeight() == 180);

    // The CPU's image, which everything measuring in pixels reads: the picture.
    auto image = (*opened)->imageFor(one.id, at);
    REQUIRE(image);
    CHECK((*image)->width() == 320);
    CHECK((*image)->height() == 180);
}

TEST_CASE("a proxy of anamorphic footage is made the shape of its picture", "[proxy][aspect]") {
    // The encoder writes square pixels, so a proxy made at the stored shape
    // would be the squeezed picture -- and an ingest transcode, which replaces
    // the media, would stay squeezed for good.
    ZARO_REQUIRE_FIXTURE("anamorphic_texture.mov");
    const std::string source = fixture("anamorphic_texture.mov");
    const std::string destination = scratch("zaro-proxy-anamorphic.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = source;
    settings.destination = destination;
    settings.width = 160;
    auto made = platform::ffmpeg::makeProxy(settings);
    REQUIRE(made);
    CHECK(made->width == 160);
    CHECK(made->height == 90);  // 16:9, the picture's shape; the storage is 4:3

    {
        OneMedia one{source, destination};
        auto opened = platform::ffmpeg::ProjectMediaSource::open(one.project);
        REQUIRE(opened);
        auto frame = (*opened)->sourceFrameFor(one.id, time::RationalTime{4, time::rates::fps25});
        REQUIRE(frame);
        CHECK((*frame)->width() == 160);
        CHECK((*frame)->displayWidth() == 320);
        CHECK((*frame)->displayHeight() == 180);
    }

    std::filesystem::remove(destination);
}

TEST_CASE("a clip stored on its side is read the right way up", "[rotation]") {
    // What a phone's portrait video is: the sensor's landscape frame and a
    // display matrix saying to turn it. Ignoring the matrix played every
    // portrait clip on its side. The fixture's bright quadrant is at the
    // stored top left, so the right way up it is at the top right.
    ZARO_REQUIRE_FIXTURE("rotated_texture.mp4");
    OneMedia one{fixture("rotated_texture.mp4")};
    CHECK(one.video.width == 320);
    CHECK(one.video.rotationDegrees == 90);
    CHECK(one.video.displayWidth() == 180);
    CHECK(one.video.displayHeight() == 320);

    auto opened = platform::ffmpeg::ProjectMediaSource::open(one.project);
    REQUIRE(opened);
    const time::RationalTime at{4, time::rates::fps25};

    // The GPU's frame: the stored pixels, and which way to turn them.
    auto frame = (*opened)->sourceFrameFor(one.id, at);
    REQUIRE(frame);
    CHECK((*frame)->width() == 320);
    CHECK((*frame)->rotation() == 90);
    CHECK((*frame)->displayWidth() == 180);
    CHECK((*frame)->displayHeight() == 320);

    // The CPU's image: turned, so the bright quadrant is where it is seen.
    auto image = (*opened)->imageFor(one.id, at);
    REQUIRE(image);
    REQUIRE((*image)->width() == 180);
    REQUIRE((*image)->height() == 320);
    const auto lum = [&](std::int32_t x, std::int32_t y) { return (*image)->at(x, y).g; };
    INFO("top left " << lum(45, 80) << ", top right " << lum(135, 80) << ", bottom left "
                     << lum(45, 240) << ", bottom right " << lum(135, 240));
    CHECK(lum(135, 80) > 0.4F);
    CHECK(lum(45, 80) < 0.1F);
    CHECK(lum(45, 240) < 0.1F);
    CHECK(lum(135, 240) < 0.1F);
}

TEST_CASE("a proxy of a clip on its side is made the right way up", "[proxy][rotation]") {
    // The encoder writes no display matrix, so a proxy made from the stored
    // frames would be a landscape picture of a portrait clip.
    ZARO_REQUIRE_FIXTURE("rotated_texture.mp4");
    const std::string source = fixture("rotated_texture.mp4");
    const std::string destination = scratch("zaro-proxy-rotated.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = source;
    settings.destination = destination;
    settings.width = 90;
    auto made = platform::ffmpeg::makeProxy(settings);
    REQUIRE(made);
    CHECK(made->width == 90);
    CHECK(made->height == 160);

    {
        OneMedia one{source, destination};
        auto opened = platform::ffmpeg::ProjectMediaSource::open(one.project);
        REQUIRE(opened);
        auto frame = (*opened)->sourceFrameFor(one.id, time::RationalTime{4, time::rates::fps25});
        REQUIRE(frame);
        CHECK((*frame)->width() == 90);
        CHECK((*frame)->rotation() == 0);
        CHECK((*frame)->displayWidth() == 180);
        CHECK((*frame)->displayHeight() == 320);
    }

    std::filesystem::remove(destination);
}

TEST_CASE("a proxy made on its side before proxies were upright is turned", "[proxy][rotation]") {
    // Proxies of portrait phone clips used to be made from the stored frames,
    // so they are landscape and carry no turn. Drawn at the original's
    // portrait size without one, the sideways picture was squeezed into it.
    ZARO_REQUIRE_FIXTURE("rotated_texture.mp4");
    ZARO_REQUIRE_FIXTURE("sideways_proxy.mp4");
    OneMedia one{fixture("rotated_texture.mp4"), fixture("sideways_proxy.mp4")};
    auto opened = platform::ffmpeg::ProjectMediaSource::open(one.project);
    REQUIRE(opened);
    const time::RationalTime at{4, time::rates::fps25};

    // The GPU's frame: the proxy's own pixels, the original's turn and size.
    auto frame = (*opened)->sourceFrameFor(one.id, at);
    REQUIRE(frame);
    CHECK((*frame)->width() == 160);
    CHECK((*frame)->height() == 90);
    CHECK((*frame)->rotation() == 90);
    CHECK((*frame)->displayWidth() == 180);
    CHECK((*frame)->displayHeight() == 320);

    // The CPU's image: the bright quadrant where the original shows it.
    auto image = (*opened)->imageFor(one.id, at);
    REQUIRE(image);
    REQUIRE((*image)->width() == 180);
    REQUIRE((*image)->height() == 320);
    const auto lum = [&](std::int32_t x, std::int32_t y) { return (*image)->at(x, y).g; };
    INFO("top left " << lum(45, 80) << ", top right " << lum(135, 80) << ", bottom left "
                     << lum(45, 240) << ", bottom right " << lum(135, 240));
    CHECK(lum(135, 80) > 0.4F);
    CHECK(lum(45, 80) < 0.1F);
    CHECK(lum(45, 240) < 0.1F);
    CHECK(lum(135, 240) < 0.1F);
}

TEST_CASE("a transcode keeps the size and changes only the codec", "[proxy][ingest]") {
    // Wider than the default proxy width on purpose: on a 320-pixel fixture,
    // "keep the source's size" and "shrink to 960" produce the same file and
    // the test proves nothing.
    ZARO_REQUIRE_FIXTURE("wide_texture.mp4");
    const std::string source = fixture("wide_texture.mp4");
    const std::string destination = scratch("zaro-ingest-transcode.mov");

    platform::ffmpeg::ProxySettings settings;
    settings.source = source;
    settings.destination = destination;
    settings.width = 0;  // the source's own size: an ingest transcode
    settings.videoCodec = "prores_ks";

    auto made = platform::ffmpeg::makeProxy(settings);
    REQUIRE(made);

    auto original = platform::ffmpeg::probe(source);
    auto ingested = platform::ffmpeg::probe(destination);
    REQUIRE(original);
    REQUIRE(ingested);
    const media::VideoStreamInfo* was = original->primaryVideo();
    const media::VideoStreamInfo* now = ingested->primaryVideo();
    REQUIRE(was != nullptr);
    REQUIRE(now != nullptr);

    CHECK(now->width == was->width);
    CHECK(now->height == was->height);
    CHECK(now->frameRate == was->frameRate);
    CHECK(now->durationInFrames().frames() == was->durationInFrames().frames());
    // The point of ingesting: an all-intra codec instead of whatever the
    // camera wrote.
    CHECK(now->width == 1280);
    CHECK(now->codecName == "prores");
    CHECK(was->codecName != "prores");

    std::filesystem::remove(destination);
}
