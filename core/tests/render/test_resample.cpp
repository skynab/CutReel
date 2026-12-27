#include <cstdint>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "zaro/core/render/Resample.h"
#include "zaro/core/render/RgbaImage.h"

using namespace zaro;
using Catch::Approx;
using render::Rgba;
using render::RgbaImage;

TEST_CASE("Shrinking averages each output pixel's box", "[resample]") {
    // Two columns, dark and light, into one: the average, not either sample.
    RgbaImage from{2, 1};
    from.at(0, 0) = Rgba{0.0F, 0.0F, 0.0F, 1.0F};
    from.at(1, 0) = Rgba{1.0F, 1.0F, 1.0F, 1.0F};
    RgbaImage to{1, 1};
    render::resizeInto(from, to);
    CHECK(to.at(0, 0).r == Approx(0.5F));
    CHECK(to.at(0, 0).a == Approx(1.0F));
}

TEST_CASE("Enlarging fills the frame to its edges", "[resample]") {
    // An enlarged picture covers the whole of what it is enlarged into. This
    // used to sample half a pixel off -- edge coordinates handed to a sampler
    // that counts from pixel centres -- so the last row and column read three
    // quarters past the picture and came out mostly transparent: a dark edge
    // along the right and bottom of every upscaled delivery and every proxy
    // brought up to its original's size.
    RgbaImage from{4, 3};
    from.fill(Rgba{0.5F, 0.25F, 0.75F, 1.0F});
    RgbaImage to{10, 7};
    render::resizeInto(from, to);
    for (std::int32_t y = 0; y < to.height(); ++y) {
        for (std::int32_t x = 0; x < to.width(); ++x) {
            INFO("at " << x << "," << y);
            CHECK(to.at(x, y).a == Approx(1.0F));
            CHECK(to.at(x, y).r == Approx(0.5F));
        }
    }
}

TEST_CASE("Enlarging keeps the picture where it was", "[resample]") {
    // A ramp doubled in width has to stay centred: the same distance from
    // dark at one end as from light at the other. A half-pixel shift reads as
    // the two ends disagreeing.
    RgbaImage from{2, 1};
    from.at(0, 0) = Rgba{0.0F, 0.0F, 0.0F, 1.0F};
    from.at(1, 0) = Rgba{1.0F, 1.0F, 1.0F, 1.0F};
    RgbaImage to{4, 1};
    render::resizeInto(from, to);
    // Output centres fall a quarter and three quarters of the way across each
    // source pixel; the outer two are held at the edge.
    CHECK(to.at(0, 0).r == Approx(0.0F).margin(1e-6));
    CHECK(to.at(1, 0).r == Approx(0.25F));
    CHECK(to.at(2, 0).r == Approx(0.75F));
    CHECK(to.at(3, 0).r == Approx(1.0F));
}

TEST_CASE("A quarter turn moves every pixel exactly", "[resample][rotation]") {
    // Three across, two down, every pixel different:
    //   0 1 2
    //   3 4 5
    RgbaImage from{3, 2};
    for (std::int32_t y = 0; y < 2; ++y) {
        for (std::int32_t x = 0; x < 3; ++x) {
            from.at(x, y) = Rgba{static_cast<float>((y * 3) + x), 0.0F, 0.0F, 1.0F};
        }
    }
    const auto at = [](const RgbaImage& image, std::int32_t x, std::int32_t y) {
        return static_cast<int>(image.at(x, y).r);
    };

    SECTION("clockwise: the left edge goes to the top") {
        //   3 0
        //   4 1
        //   5 2
        const RgbaImage turned = render::rotatedClockwise(from, 90);
        REQUIRE(turned.width() == 2);
        REQUIRE(turned.height() == 3);
        CHECK(at(turned, 0, 0) == 3);
        CHECK(at(turned, 1, 0) == 0);
        CHECK(at(turned, 0, 2) == 5);
        CHECK(at(turned, 1, 2) == 2);
    }
    SECTION("a half turn") {
        const RgbaImage turned = render::rotatedClockwise(from, 180);
        REQUIRE(turned.width() == 3);
        CHECK(at(turned, 0, 0) == 5);
        CHECK(at(turned, 2, 1) == 0);
    }
    SECTION("three quarters: the left edge goes to the bottom") {
        //   2 5
        //   1 4
        //   0 3
        const RgbaImage turned = render::rotatedClockwise(from, 270);
        REQUIRE(turned.width() == 2);
        REQUIRE(turned.height() == 3);
        CHECK(at(turned, 0, 0) == 2);
        CHECK(at(turned, 0, 2) == 0);
        CHECK(at(turned, 1, 2) == 3);
    }
    SECTION("a full turn, or none, changes nothing") {
        CHECK(at(render::rotatedClockwise(from, 360), 2, 1) == 5);
        CHECK(at(render::rotatedClockwise(from, 0), 1, 0) == 1);
    }
}
