#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/Parallel.h"
#include "zaro/core/render/ColorPipeline.h"
#include "zaro/core/render/Compositing.h"
#include "zaro/core/render/RgbaImage.h"

using namespace zaro;

namespace {

/// How many times each row was done, over one call. An empty piece counts as
/// a row done twice: there is no way to report it from a worker, where Catch2's
/// assertions are not safe to use.
std::vector<std::int32_t> visits(std::int32_t count, std::int32_t minRows) {
    std::vector<std::atomic<std::int32_t>> seen(static_cast<std::size_t>(count));
    parallelRows(count, minRows, [&](std::int32_t first, std::int32_t last) {
        if (first >= last) {
            seen[0].fetch_add(1);
        }
        for (std::int32_t row = first; row < last; ++row) {
            seen[static_cast<std::size_t>(row)].fetch_add(1);
        }
    });
    std::vector<std::int32_t> out;
    out.reserve(seen.size());
    for (const auto& row : seen) {
        out.push_back(row.load());
    }
    return out;
}

/// A picture with something different in every pixel, so a row done twice,
/// skipped or done from the wrong place shows.
render::RgbaImage pattern(std::int32_t width, std::int32_t height) {
    render::RgbaImage image{width, height};
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            const auto fx = static_cast<float>(x) / static_cast<float>(width);
            const auto fy = static_cast<float>(y) / static_cast<float>(height);
            const float a = 0.25F + (0.75F * fx);
            image.at(x, y) = render::Rgba{fx * a, fy * a, (1.0F - fx) * fy * a, a};
        }
    }
    return image;
}

}  // namespace

TEST_CASE("Every row is done exactly once, however the rows split", "[parallel]") {
    for (const std::int32_t count : {1, 2, 3, 7, 64, 1000, 1080, 2161}) {
        for (const std::int32_t minRows : {1, 4, 100}) {
            const auto seen = visits(count, minRows);
            for (std::size_t row = 0; row < seen.size(); ++row) {
                INFO("count " << count << ", minRows " << minRows << ", row " << row);
                CHECK(seen[row] == 1);
            }
        }
    }
    // Nothing to do is not a call.
    bool called = false;
    parallelRows(0, 1, [&](std::int32_t, std::int32_t) { called = true; });
    CHECK_FALSE(called);
}

TEST_CASE("Work too small to hand over stays on the calling thread", "[parallel]") {
    const std::thread::id here = std::this_thread::get_id();
    std::int32_t pieces = 0;
    bool elsewhere = false;
    // Fewer rows than two pieces' worth: one piece, here.
    parallelRows(30, 16, [&](std::int32_t first, std::int32_t last) {
        ++pieces;
        elsewhere = elsewhere || std::this_thread::get_id() != here;
        CHECK(first == 0);
        CHECK(last == 30);
    });
    CHECK(pieces == 1);
    CHECK_FALSE(elsewhere);

    // 16,000 pixels a piece: a test's frame is one piece, a 1080p one many.
    CHECK(rowsWorthAPiece(64) == 256);
    CHECK(rowsWorthAPiece(1920) == 8);
    CHECK(rowsWorthAPiece(100000) == 1);
    CHECK(rowsWorthAPiece(0) >= 1);
    CHECK(parallelThreads() >= 1);
}

TEST_CASE("A call from inside a piece runs in place", "[parallel]") {
    std::atomic<std::int32_t> inner{0};
    parallelRows(64, 1, [&](std::int32_t first, std::int32_t last) {
        for (std::int32_t row = first; row < last; ++row) {
            parallelRows(8, 1, [&](std::int32_t a, std::int32_t b) { inner.fetch_add(b - a); });
        }
    });
    CHECK(inner.load() == 64 * 8);
}

TEST_CASE("Several threads can split work at once", "[parallel]") {
    // The export's thread, the monitor's and a thumbnail worker can all be
    // compositing at the same moment, each through the one pool.
    std::vector<std::thread> callers;
    std::vector<std::int32_t> wrong(6, 0);
    for (std::size_t caller = 0; caller < wrong.size(); ++caller) {
        callers.emplace_back([&wrong, caller] {
            for (std::int32_t round = 0; round < 40; ++round) {
                for (const std::int32_t seen : visits(500 + round, 3)) {
                    wrong[caller] += seen == 1 ? 0 : 1;
                }
            }
        });
    }
    for (auto& thread : callers) {
        thread.join();
    }
    for (const std::int32_t count : wrong) {
        CHECK(count == 0);
    }
}

TEST_CASE("The calling thread always does the first piece", "[parallel]") {
    // Not left to the race between the caller and workers that are already
    // awake: on a small job they could take every piece before the caller
    // reached one, and the caller's own work -- and a throw from it -- would
    // happen only some of the time.
    const std::thread::id here = std::this_thread::get_id();
    std::int32_t elsewhere = 0;
    for (std::int32_t round = 0; round < 300; ++round) {
        std::atomic<bool> firstHere{false};
        parallelRows(64, 1, [&](std::int32_t first, std::int32_t) {
            if (first == 0 && std::this_thread::get_id() == here) {
                firstHere.store(true);
            }
        });
        elsewhere += firstHere.load() ? 0 : 1;
    }
    CHECK(elsewhere == 0);
}

TEST_CASE("A piece that throws on the calling thread is rethrown", "[parallel]") {
    // A throw on a worker would end the program, so only the caller's own
    // pieces can throw. This one throws on every piece the caller does, and
    // the caller always does the first.
    const std::thread::id here = std::this_thread::get_id();
    std::atomic<std::int32_t> done{0};
    CHECK_THROWS_AS(parallelRows(400, 1,
                                 [&](std::int32_t, std::int32_t) {
                                     if (std::this_thread::get_id() == here) {
                                         throw std::runtime_error{"piece"};
                                     }
                                     done.fetch_add(1);
                                 }),
                    std::runtime_error);
    // And the pool still works afterwards.
    for (const std::int32_t seen : visits(1080, 8)) {
        CHECK(seen == 1);
    }
}

TEST_CASE("A frame split across cores is the frame done in one piece", "[parallel][render]") {
    // The conversions and the compositing loops run their rows on every core.
    // Splitting by row cannot change a pixel, and this holds them to it: the
    // same work at a width that makes one piece of the whole frame and at one
    // that splits it, compared pixel for pixel.
    const std::int32_t width = 1920;
    const std::int32_t height = 64;
    const render::RgbaImage source = pattern(width, height);

    // 8-bit for the encoder, split (1920 wide is 8 rows a piece)...
    std::vector<std::uint8_t> split(static_cast<std::size_t>(width) * height * 3);
    REQUIRE(
        render::toDisplayRgb24(source, split.data(), width * 3, media::TransferFunction::BT709));
    // ...against the same rows one at a time, each converted on its own.
    std::vector<std::uint8_t> rowByRow(split.size());
    for (std::int32_t y = 0; y < height; ++y) {
        render::RgbaImage row{width, 1};
        for (std::int32_t x = 0; x < width; ++x) {
            row.at(x, 0) = source.at(x, y);
        }
        REQUIRE(render::toDisplayRgb24(row,
                                       rowByRow.data() + (static_cast<std::size_t>(y) * width * 3),
                                       width * 3, media::TransferFunction::BT709));
    }
    CHECK(split == rowByRow);

    // Laid over a background, transformed, the same way.
    render::RgbaImage whole{width, height};
    render::RgbaImage rows{width, height};
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            whole.at(x, y) = render::Rgba{0.1F, 0.2F, 0.3F, 1.0F};
            rows.at(x, y) = whole.at(x, y);
        }
    }
    model::Transform moved;
    moved.positionX = 13.25;
    moved.scaleX = 0.8;
    moved.scaleY = 0.8;
    moved.rotationDegrees = 7.0;
    render::drawTransformed(source, whole, moved, model::BlendMode::Normal, {});
    std::int32_t different = 0;
    for (std::int32_t y = 0; y < height; ++y) {
        // One row at a time is one piece at a time: below the size worth
        // splitting, so it runs as the plain loop it replaced.
        render::RgbaImage band{width, 1};
        for (std::int32_t x = 0; x < width; ++x) {
            band.at(x, 0) = rows.at(x, y);
        }
        model::Transform shifted = moved;
        // The band is the destination's row y: centred one row high, so the
        // same output pixel samples the same source point.
        shifted.positionY = moved.positionY + (height * 0.5) - (y + 0.5);
        render::drawTransformed(source, band, shifted, model::BlendMode::Normal, {});
        for (std::int32_t x = 0; x < width; ++x) {
            const render::Rgba& a = whole.at(x, y);
            const render::Rgba& b = band.at(x, 0);
            different += (a.r != b.r || a.g != b.g || a.b != b.b || a.a != b.a) ? 1 : 0;
        }
    }
    CHECK(different == 0);
}
