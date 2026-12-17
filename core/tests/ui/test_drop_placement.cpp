#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/ui/DropPlacement.h"
#include "zaro/ui/TimelineLayout.h"

#include "ModelFixtures.h"

using namespace zaro;
using ui::DropItem;
using ui::DropSpot;
using ui::TimelineLayout;

namespace {

/// The layout the timeline tests use: 26px ruler, 60px picture rows, 50px
/// sound rows, no gaps. Over the fixture's V1, V2 and A1 that puts V2 at
/// 26..86, V1 at 86..146 and A1 at 146..196.
TimelineLayout makeLayout() {
    TimelineLayout::Metrics metrics;
    metrics.pixelsPerSecond = 100.0;
    metrics.headerWidth = 150;
    metrics.rulerHeight = 26;
    metrics.videoTrackHeight = 60;
    metrics.audioTrackHeight = 50;
    metrics.trackGap = 0;

    TimelineLayout layout{metrics};
    layout.setViewportSize(1000, 600);
    return layout;
}

constexpr std::int32_t kV2Y = 50;
constexpr std::int32_t kV1Y = 100;
constexpr std::int32_t kA1Y = 160;
/// Below the last row, over nothing.
constexpr std::int32_t kPastY = 300;
/// Inside the band under the ruler that asks for a new picture row.
constexpr std::int32_t kTopBandY = 30;

constexpr DropItem kTake{.picture = true, .sound = true};
constexpr DropItem kPictureOnly{.picture = true};
constexpr DropItem kSoundOnly{.sound = true};
constexpr DropItem kTitle{.picture = true, .title = true};

DropSpot dropAt(const testing::Fixture& f, const DropItem& item, std::int32_t y,
                std::int64_t start = 100, std::int64_t duration = 50) {
    return ui::dropSpotAt(f.sequence(), makeLayout(), item, y, f.at(start), f.at(duration));
}

}  // namespace

TEST_CASE("A take dropped on a picture row brings its sound to the first sound row", "[ui][drop]") {
    testing::Fixture f;
    const DropSpot spot = dropAt(f, kTake, kV1Y);

    CHECK(spot.at.kind == model::TrackKind::Video);
    CHECK(spot.at.track == f.v1);
    CHECK_FALSE(spot.at.newTrack);
    REQUIRE(spot.partner.has_value());
    CHECK(spot.partner->kind == model::TrackKind::Audio);
    CHECK(spot.partner->track == f.a1);
    CHECK_FALSE(spot.partner->newTrack);

    CHECK(spot.start == f.at(100));
    CHECK(spot.duration == f.at(50));
}

TEST_CASE("A take dropped on a sound row brings its picture to the first picture row",
          "[ui][drop]") {
    testing::Fixture f;
    const DropSpot spot = dropAt(f, kTake, kA1Y);

    CHECK(spot.at.kind == model::TrackKind::Audio);
    CHECK(spot.at.track == f.a1);
    REQUIRE(spot.partner.has_value());
    CHECK(spot.partner->kind == model::TrackKind::Video);
    CHECK(spot.partner->track == f.v1);  // V1, not V2: the first of the picture rows
}

TEST_CASE("A row with something in the way, or a locked one, asks for a new row", "[ui][drop]") {
    testing::Fixture f;

    SECTION("occupied") {
        // 120..170 overlaps the 100..150 the drop wants.
        REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(120, 50))));
        const DropSpot spot = dropAt(f, kTake, kV1Y);
        CHECK(spot.at.kind == model::TrackKind::Video);
        CHECK(spot.at.newTrack);
        CHECK_FALSE(spot.at.track.isValid());
        // The other half is decided on its own row, which is still free.
        REQUIRE(spot.partner.has_value());
        CHECK(spot.partner->track == f.a1);
        CHECK_FALSE(spot.partner->newTrack);
    }

    SECTION("occupied only outside the drop's own span") {
        REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(0, 100))));
        const DropSpot spot = dropAt(f, kTake, kV1Y);  // starts exactly where that one ends
        CHECK(spot.at.track == f.v1);
        CHECK_FALSE(spot.at.newTrack);
    }

    SECTION("locked") {
        f.track(f.a1).setLocked(true);
        const DropSpot spot = dropAt(f, kTake, kV1Y);
        CHECK(spot.at.track == f.v1);
        REQUIRE(spot.partner.has_value());
        CHECK(spot.partner->kind == model::TrackKind::Audio);
        CHECK(spot.partner->newTrack);
    }
}

TEST_CASE("Sound with no picture goes to a sound row whatever it was aimed at", "[ui][drop]") {
    testing::Fixture f;
    const DropSpot spot = dropAt(f, kSoundOnly, kV2Y);

    CHECK(spot.at.kind == model::TrackKind::Audio);
    CHECK(spot.at.track == f.a1);
    CHECK_FALSE(spot.partner.has_value());
}

TEST_CASE("A title goes to a picture row whatever it was aimed at, alone", "[ui][drop]") {
    testing::Fixture f;
    const DropSpot spot = dropAt(f, kTitle, kA1Y);

    CHECK(spot.at.kind == model::TrackKind::Video);
    CHECK(spot.at.track == f.v1);
    CHECK_FALSE(spot.partner.has_value());
}

TEST_CASE("A picture with no sound has no other half on a picture row", "[ui][drop]") {
    testing::Fixture f;
    const DropSpot spot = dropAt(f, kPictureOnly, kV2Y);

    CHECK(spot.at.kind == model::TrackKind::Video);
    CHECK(spot.at.track == f.v2);
    CHECK_FALSE(spot.partner.has_value());
}

TEST_CASE("A picture with no sound goes to a picture row whatever it was aimed at, alone",
          "[ui][drop]") {
    testing::Fixture f;

    SECTION("aimed at a sound row") {
        // It used to land on A1 as a silent sound clip, with its picture on V1
        // linked to it.
        const DropSpot spot = dropAt(f, kPictureOnly, kA1Y);
        CHECK(spot.at.kind == model::TrackKind::Video);
        CHECK(spot.at.track == f.v1);
        CHECK_FALSE(spot.at.newTrack);
        CHECK_FALSE(spot.partner.has_value());
    }

    SECTION("let go of past the last sound row") {
        // No new sound row for it either: it has nothing to put on one.
        const DropSpot spot = dropAt(f, kPictureOnly, kPastY);
        CHECK(spot.at.kind == model::TrackKind::Video);
        CHECK(spot.at.track == f.v1);
        CHECK_FALSE(spot.partner.has_value());
    }
}

TEST_CASE("The band under the ruler asks for a new picture row", "[ui][drop]") {
    testing::Fixture f;

    SECTION("for anything with a picture, even with room on the row under it") {
        const DropSpot spot = dropAt(f, kTake, kTopBandY);
        CHECK(spot.at.kind == model::TrackKind::Video);
        CHECK(spot.at.newTrack);
        REQUIRE(spot.partner.has_value());
        CHECK(spot.partner->track == f.a1);

        CHECK(dropAt(f, kTitle, kTopBandY).at.newTrack);
    }

    SECTION("but not for sound, which has no picture row to open") {
        const DropSpot spot = dropAt(f, kSoundOnly, kTopBandY);
        CHECK(spot.at.kind == model::TrackKind::Audio);
        CHECK(spot.at.track == f.a1);
        CHECK_FALSE(spot.at.newTrack);
    }

    SECTION("and just below the band is the row itself") {
        const DropSpot spot = dropAt(f, kTake, 26 + ui::kNewRowBand);
        CHECK(spot.at.track == f.v2);
        CHECK_FALSE(spot.at.newTrack);
    }
}

TEST_CASE("Past the last sound row asks for a new sound row", "[ui][drop]") {
    testing::Fixture f;

    const DropSpot sound = dropAt(f, kSoundOnly, kPastY);
    CHECK(sound.at.kind == model::TrackKind::Audio);
    CHECK(sound.at.newTrack);

    // A take let go of there lands its sound on the new row, and its picture
    // on V1 as usual.
    const DropSpot take = dropAt(f, kTake, kPastY);
    CHECK(take.at.kind == model::TrackKind::Audio);
    CHECK(take.at.newTrack);
    REQUIRE(take.partner.has_value());
    CHECK(take.partner->track == f.v1);
}

TEST_CASE("On a sequence with no rows, everything asks for one", "[ui][drop]") {
    testing::Fixture f;
    model::Sequence empty{f.project.ids().next<model::SequenceTag>(), "Empty",
                          f.sequence().frameRate()};
    const TimelineLayout layout = makeLayout();
    const auto drop = [&](const DropItem& item, std::int32_t y) {
        return ui::dropSpotAt(empty, layout, item, y, f.at(0), f.at(50));
    };

    // The top of the picture block and the top of the sound block are the same
    // pixel here, and the band still means picture.
    const DropSpot top = drop(kTake, kTopBandY);
    CHECK(top.at.kind == model::TrackKind::Video);
    CHECK(top.at.newTrack);
    REQUIRE(top.partner.has_value());
    CHECK(top.partner->kind == model::TrackKind::Audio);
    CHECK(top.partner->newTrack);

    const DropSpot below = drop(kTake, 100);
    CHECK(below.at.kind == model::TrackKind::Audio);
    CHECK(below.at.newTrack);
    REQUIRE(below.partner.has_value());
    CHECK(below.partner->kind == model::TrackKind::Video);
    CHECK(below.partner->newTrack);
}

TEST_CASE("A drop never starts before the sequence does", "[ui][drop]") {
    testing::Fixture f;
    const DropSpot spot = dropAt(f, kTake, kV1Y, -10);
    CHECK(spot.start == f.at(0));
    CHECK(spot.duration == f.at(50));
}
