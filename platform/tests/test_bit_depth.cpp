// More than 8 bits, from the working space to the file.
//
// The compositor has always worked in float, on the CPU and the GPU both; the
// encoder threw that away by handing its conversion 8-bit RGB. A ProRes said
// it was 10 bits and held 8 of picture, and a 16-bit PNG could not be asked
// for at all. These measure the steps a slow ramp comes out with, because a
// file that is deep in name and banded in fact looks exactly like it worked.

#include <QImage>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/media/VideoFrame.h"
#include "zaro/core/render/RgbaImage.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

using namespace zaro;
using platform::ffmpeg::pictureDepthsFor;

namespace {

/// A fresh, empty folder of the scratch directory.
std::filesystem::path freshFolder(const char* name) {
    const std::filesystem::path folder = std::filesystem::path{ZARO_SCRATCH_DIR} / name;
    std::error_code code;
    std::filesystem::remove_all(folder, code);
    std::filesystem::create_directories(folder);
    return folder;
}

/// A slow grey ramp across the frame: a tenth of the range in linear light,
/// which 8 bits gives a couple of dozen steps and 10 bits nearly a hundred.
render::RgbaImage slowRamp(std::int32_t width, std::int32_t height) {
    render::RgbaImage image{width, height};
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            const float v = 0.20F + (0.10F * static_cast<float>(x) / static_cast<float>(width - 1));
            image.row(y)[x] = render::Rgba{v, v, v, 1.0F};
        }
    }
    return image;
}

Status writeFrames(platform::ffmpeg::EncodeSettings settings, const render::RgbaImage& frame,
                   int count) {
    auto encoder = platform::ffmpeg::Encoder::open(settings);
    if (!encoder) {
        return encoder.error();
    }
    for (int i = 0; i < count; ++i) {
        if (Status status = (*encoder)->writeVideo(frame); !status) {
            return status;
        }
    }
    return (*encoder)->finish();
}

platform::ffmpeg::EncodeSettings pictureSettings(const std::string& path, std::int32_t depth) {
    platform::ffmpeg::EncodeSettings settings;
    settings.path = path;
    settings.width = 256;
    settings.height = 2;
    settings.frameRate = time::rates::fps25;
    settings.includeAudio = false;
    settings.bitDepth = depth;
    return settings;
}

/// BitsPerSample of a little-endian TIFF's first picture, from its header: the
/// one fact needed, without a TIFF reader to get it.
int tiffBitsPerSample(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
    const auto u16 = [&](std::size_t at) {
        return at + 1 < bytes.size() ? bytes[at] | (bytes[at + 1] << 8) : 0;
    };
    const auto u32 = [&](std::size_t at) {
        return at + 3 < bytes.size() ? static_cast<std::size_t>(u16(at)) |
                                           (static_cast<std::size_t>(u16(at + 2)) << 16)
                                     : 0;
    };
    if (bytes.size() < 8 || bytes[0] != 'I' || bytes[1] != 'I') {
        return 0;
    }
    const std::size_t directory = u32(4);
    const int entries = u16(directory);
    for (int i = 0; i < entries; ++i) {
        const std::size_t entry = directory + 2 + (static_cast<std::size_t>(i) * 12);
        if (u16(entry) != 258) {  // BitsPerSample
            continue;
        }
        const std::size_t count = u32(entry + 4);
        // One value fits in the entry; three are at the offset it holds.
        return count == 1 ? u16(entry + 8) : u16(u32(entry + 8));
    }
    return 0;
}

bool has(const std::vector<std::int32_t>& depths, std::int32_t depth) {
    return std::find(depths.begin(), depths.end(), depth) != depths.end();
}

}  // namespace

TEST_CASE("Each kind of delivery says what depths it can be written at", "[depth]") {
    const auto png = pictureDepthsFor("frames_%06d.png", "", false);
    CHECK(png.standard == 8);
    CHECK(has(png.available, 8));
    CHECK(has(png.available, 16));
    CHECK_FALSE(has(png.available, 10));  // 10 bits would be 16 written, so is not offered

    const auto tiff = pictureDepthsFor("frames_%06d.tif", "", true);
    CHECK(tiff.standard == 8);
    CHECK(has(tiff.available, 16));

    const auto prores = pictureDepthsFor("master.mov", "", false);
    CHECK(prores.standard == 10);
    CHECK(prores.available == std::vector<std::int32_t>{10});
    CHECK(pictureDepthsFor("graphic.mov", "prores_ks", true).available ==
          std::vector<std::int32_t>{10});

    const auto jpeg = pictureDepthsFor("frames_%06d.jpg", "", false);
    CHECK(jpeg.standard == 8);
    CHECK(jpeg.available == std::vector<std::int32_t>{8});

    CHECK(pictureDepthsFor("mix.wav", "", false).available.empty());
    CHECK(pictureDepthsFor("cut.mp4", "no-such-encoder", false).available.empty());

    // H.264 and H.265 are whatever x264 and x265 were built for, which this
    // test reports rather than requires; 8 is always there.
    for (const char* codec : {"libx264", "libx265"}) {
        const auto movie = pictureDepthsFor("cut.mp4", codec, false);
        std::string list;
        for (const std::int32_t depth : movie.available) {
            list += " " + std::to_string(depth);
        }
        std::printf("  %s writes:%s\n", codec,
                    list.empty() ? " nothing (not built)" : list.c_str());
        if (!movie.available.empty()) {
            CHECK(movie.standard == 8);
            CHECK(has(movie.available, 8));
        }
    }
}

TEST_CASE("A 16-bit PNG holds 16 bits of picture, not 8 padded out", "[depth]") {
    const std::filesystem::path folder = freshFolder("depth_png");
    const render::RgbaImage ramp = slowRamp(256, 2);

    REQUIRE(writeFrames(pictureSettings((folder / "deep_%06d.png").string(), 16), ramp, 1));
    REQUIRE(writeFrames(pictureSettings((folder / "flat_%06d.png").string(), 0), ramp, 1));

    const QImage deep{QString::fromStdString((folder / "deep_000000.png").string())};
    const QImage flat{QString::fromStdString((folder / "flat_000000.png").string())};
    REQUIRE_FALSE(deep.isNull());
    REQUIRE_FALSE(flat.isNull());
    CHECK(deep.depth() == 64);  // Qt reads a 16-bit PNG as 16 bits a channel
    CHECK(flat.depth() <= 32);

    std::set<int> deepSteps;
    std::set<int> flatSteps;
    bool offTheEightBitRule = false;
    for (int x = 0; x < 256; ++x) {
        const int fine = deep.pixelColor(x, 0).rgba64().red();
        deepSteps.insert(fine);
        flatSteps.insert(flat.pixelColor(x, 0).red());
        offTheEightBitRule = offTheEightBitRule || (fine % 257) != 0;
    }
    std::printf("  16-bit PNG: %zu steps across the ramp, 8-bit: %zu\n", deepSteps.size(),
                flatSteps.size());
    // An 8-bit value written as 16 is a multiple of 257; a real one is not.
    CHECK(offTheEightBitRule);
    CHECK(deepSteps.size() > 200);
    CHECK(flatSteps.size() < 40);
}

TEST_CASE("A 16-bit TIFF says 16 bits a sample", "[depth]") {
    const std::filesystem::path folder = freshFolder("depth_tiff");
    const render::RgbaImage ramp = slowRamp(256, 2);
    REQUIRE(writeFrames(pictureSettings((folder / "deep_%06d.tif").string(), 16), ramp, 1));
    REQUIRE(writeFrames(pictureSettings((folder / "flat_%06d.tif").string(), 0), ramp, 1));
    CHECK(tiffBitsPerSample(folder / "deep_000000.tif") == 16);
    CHECK(tiffBitsPerSample(folder / "flat_000000.tif") == 8);
}

TEST_CASE("ProRes carries 10 bits of picture, not 8 stored in 10", "[depth]") {
    // Nothing to ask for: ProRes is a 10-bit codec, and every ProRes this
    // program wrote before had 8 bits of picture in it. The Deliver panel said
    // "10-bit" all along; this is what makes that true.
    const std::filesystem::path folder = freshFolder("depth_prores");
    const std::string path = (folder / "master.mov").string();
    platform::ffmpeg::EncodeSettings settings;
    settings.path = path;
    settings.width = 256;
    settings.height = 16;
    settings.frameRate = time::rates::fps25;
    settings.includeAudio = false;
    settings.videoCodec = "prores_ks";
    REQUIRE(writeFrames(settings, slowRamp(256, 16), 2));

    media::DecoderOptions options;
    options.mode = media::DecodeMode::ForceSoftware;
    auto decoder = platform::ffmpeg::openVideoDecoder(path, options);
    REQUIRE(decoder);
    auto frame = (*decoder)->nextFrame();
    REQUIRE(frame);
    REQUIRE(frame->format() == media::PixelFormat::YUV422P10);
    std::set<int> steps;
    for (std::int32_t x = 0; x < frame->width(); ++x) {
        steps.insert(frame->sampleAt(x, frame->height() / 2, 0));
    }
    std::printf("  ProRes: %zu steps of luma across the ramp\n", steps.size());
    // Fed 8 bits, a grey ramp's luma has as many steps as its 8-bit values:
    // about 27 here. Fed the working space, nearly four times that.
    CHECK(steps.size() > 60);
}

TEST_CASE("A depth the file cannot hold is refused, not padded out", "[depth]") {
    const std::filesystem::path folder = freshFolder("depth_refused");
    const render::RgbaImage ramp = slowRamp(256, 2);

    // JPEG holds 8 bits; the best it could do with 16 is 8 of them.
    auto jpeg =
        platform::ffmpeg::Encoder::open(pictureSettings((folder / "frames_%06d.jpg").string(), 16));
    REQUIRE_FALSE(jpeg);
    CHECK(jpeg.error().code() == ErrorCode::Unsupported);
    CHECK(jpeg.error().message().find("16 bits") != std::string::npos);

    // A picture sequence is 8 or 16, nothing between.
    CHECK_FALSE(
        platform::ffmpeg::Encoder::open(pictureSettings((folder / "f_%06d.png").string(), 10)));

    // ProRes is 10 and only 10.
    platform::ffmpeg::EncodeSettings prores = pictureSettings((folder / "m.mov").string(), 8);
    prores.videoCodec = "prores_ks";
    auto refused = platform::ffmpeg::Encoder::open(prores);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().message().find("10 bits") != std::string::npos);
    prores.bitDepth = 10;
    CHECK(platform::ffmpeg::Encoder::open(prores));

    // Nobody's H.264 is 16 bits.
    platform::ffmpeg::EncodeSettings movie = pictureSettings((folder / "c.mp4").string(), 16);
    movie.videoCodec = "libx264";
    CHECK_FALSE(platform::ffmpeg::Encoder::open(movie));
}
