#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/ui/ClipDrag.h"
#include "zaro/ui/TimelineLayout.h"

#include "ModelFixtures.h"

using namespace zaro;
using edit::ClipRef;
using ui::MoveTarget;
using ui::TimelineLayout;

namespace {

/// The layout the drop-placement tests use: 26px ruler, 60px picture rows,
/// 50px sound rows, no gaps. Over the fixture's V1, V2 and A1 that puts V2 at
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

/// Put a clip on `track` and say which one it became.
ClipRef place(testing::Fixture& f, model::TrackId track, std::int64_t start,
              std::int64_t duration) {
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(track), f.clip(start, duration))));
    return ClipRef{track, f.track(track).clipAt(f.at(start))->id};
}

/// A take: picture on V1 and its sound on A1, linked.
std::pair<ClipRef, ClipRef> placeTake(testing::Fixture& f, std::int64_t start,
                                      std::int64_t duration) {
    const ClipRef picture = place(f, f.v1, start, duration);
    const ClipRef sound = place(f, f.a1, start, duration);
    REQUIRE(f.run(edit::makeLinkClips(f.project, f.sequenceId, {picture, sound})));
    return {picture, sound};
}

const model::Clip& clipOf(const testing::Fixture& f, const ClipRef& ref) {
    const model::Clip* clip = f.track(ref.track).find(ref.clip);
    REQUIRE(clip != nullptr);
    return *clip;
}

bool contains(const std::vector<ClipRef>& refs, const ClipRef& ref) {
    return std::any_of(refs.begin(), refs.end(), [&ref](const ClipRef& had) {
        return had.track == ref.track && had.clip == ref.clip;
    });
}

}  // namespace

// --- Where a dragged clip lands ---------------------------------------------

TEST_CASE("A dragged clip goes to the row under the pointer when it may", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    const auto target = ui::moveTargetAt(f.sequence(), makeLayout(), clip, false, kV2Y, f.at(150));
    REQUIRE(target.has_value());
    CHECK(target->track == f.v2);
    CHECK(target->start == f.at(150));
    CHECK(target->delta == f.at(50));
}

TEST_CASE("A dragged clip stays on its own row where it may not go", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);
    const auto targetAt = [&](std::int32_t y) {
        const auto target = ui::moveTargetAt(f.sequence(), makeLayout(), clip, false, y, f.at(120));
        REQUIRE(target.has_value());
        return *target;
    };

    SECTION("a row of the other kind") {
        // Picture on a sound row would draw as an empty block. The clip still
        // moves in time; it just keeps its row.
        const MoveTarget target = targetAt(kA1Y);
        CHECK(target.track == f.v1);
        CHECK(target.delta == f.at(20));
    }

    SECTION("a locked row") {
        f.track(f.v2).setLocked(true);
        CHECK(targetAt(kV2Y).track == f.v1);
    }

    SECTION("nothing at all") {
        CHECK(targetAt(kPastY).track == f.v1);
    }

    SECTION("its own row") {
        CHECK(targetAt(kV1Y).track == f.v1);
    }
}

TEST_CASE("A set being dragged stays on its own rows", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    const auto target = ui::moveTargetAt(f.sequence(), makeLayout(), clip, true, kV2Y, f.at(150));
    REQUIRE(target.has_value());
    CHECK(target->track == f.v1);
    CHECK(target->delta == f.at(50));
}

TEST_CASE("A dragged clip never starts before the sequence does", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    const auto target = ui::moveTargetAt(f.sequence(), makeLayout(), clip, false, kV1Y, f.at(-30));
    REQUIRE(target.has_value());
    CHECK(target->start == f.at(0));
    CHECK(target->delta == f.at(-100));
}

TEST_CASE("A clip that is not in the sequence has nowhere to land", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef missing{f.v1, f.project.ids().next<model::ClipTag>()};
    CHECK_FALSE(
        ui::moveTargetAt(f.sequence(), makeLayout(), missing, false, kV1Y, f.at(0)).has_value());
}

TEST_CASE("Letting go moves something only if the row or the start changed", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    CHECK_FALSE(ui::moves(clip, MoveTarget{f.v1, f.at(100), f.at(0)}));
    CHECK(ui::moves(clip, MoveTarget{f.v1, f.at(110), f.at(10)}));
    CHECK(ui::moves(clip, MoveTarget{f.v2, f.at(100), f.at(0)}));
}

// --- The edit a move makes --------------------------------------------------

TEST_CASE("A single clip moves to its target, and its link partner follows in time", "[ui][drag]") {
    testing::Fixture f;
    const auto [picture, sound] = placeTake(f, 100, 50);

    const auto target =
        ui::moveTargetAt(f.sequence(), makeLayout(), picture, false, kV2Y, f.at(140));
    REQUIRE(target.has_value());
    ZARO_REQUIRE_EDIT(f, ui::moveEdit(f.project, f.sequenceId, {picture}, picture, *target));

    CHECK(f.track(f.v1).clips().empty());
    CHECK(f.layout(f.v2) == "140-190@500");
    // The sound stays on its own row and shifts by the same 40 frames.
    CHECK(f.layout(f.a1) == "140-190@500");
}

TEST_CASE("A set moves by however far the dragged clip moved, on its own rows", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef first = place(f, f.v1, 100, 50);
    const ClipRef second = place(f, f.v2, 300, 20);
    const std::vector<ClipRef> selection{first, second};

    // Aimed at V2, which a set does not get to choose.
    const auto target = ui::moveTargetAt(f.sequence(), makeLayout(), first, true, kV2Y, f.at(130));
    REQUIRE(target.has_value());
    ZARO_REQUIRE_EDIT(f, ui::moveEdit(f.project, f.sequenceId, selection, first, *target));

    CHECK(f.layout(f.v1) == "130-180@500");
    CHECK(f.layout(f.v2) == "330-350@500");
}

TEST_CASE("Letting go where nothing changes is not an edit", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);
    const MoveTarget still{f.v1, f.at(100), f.at(0)};

    const auto built = ui::moveEdit(f.project, f.sequenceId, {clip}, clip, still);
    REQUIRE_FALSE(built);
    CHECK(built.error().code() == ErrorCode::InvalidData);
}

// --- What a gesture carries with it -----------------------------------------

TEST_CASE("A gesture carries the link partners of what is selected, each once", "[ui][drag]") {
    testing::Fixture f;
    const auto [picture, sound] = placeTake(f, 100, 50);
    const ClipRef loose = place(f, f.v2, 400, 25);

    SECTION("the picture brings its sound") {
        const auto all = ui::withLinkedPartners(f.sequence(), {picture});
        CHECK(all.size() == 2);
        CHECK(contains(all, picture));
        CHECK(contains(all, sound));
    }

    SECTION("selecting both halves still lists each once") {
        const auto all = ui::withLinkedPartners(f.sequence(), {sound, picture});
        CHECK(all.size() == 2);
    }

    SECTION("a clip with no link brings nothing") {
        const auto all = ui::withLinkedPartners(f.sequence(), {loose});
        REQUIRE(all.size() == 1);
        CHECK(contains(all, loose));
    }

    SECTION("a partner on a locked row stays behind") {
        f.track(f.a1).setLocked(true);
        const auto all = ui::withLinkedPartners(f.sequence(), {picture});
        REQUIRE(all.size() == 1);
        CHECK(contains(all, picture));
    }
}

// --- Duplicating ------------------------------------------------------------

TEST_CASE("A duplicate is a fresh take, linked to itself rather than to its original",
          "[ui][drag]") {
    testing::Fixture f;
    const auto [picture, sound] = placeTake(f, 100, 50);
    const model::LinkId original = clipOf(f, picture).link;
    REQUIRE(original.isValid());

    // Dragged up to V2 and along by 200 frames.
    const auto target =
        ui::moveTargetAt(f.sequence(), makeLayout(), picture, false, kV2Y, f.at(300));
    REQUIRE(target.has_value());
    const auto copies = ui::duplicatesAt(
        f.project, f.sequenceId, ui::withLinkedPartners(f.sequence(), {picture}), picture, *target);
    REQUIRE(copies.size() == 2);

    const auto onTrack = [&copies](model::TrackId track) -> const edit::PastedClip* {
        for (const edit::PastedClip& copy : copies) {
            if (copy.track == track) {
                return &copy;
            }
        }
        return nullptr;
    };
    // Only the dragged clip changes rows; its sound stays on A1.
    const edit::PastedClip* pictureCopy = onTrack(f.v2);
    const edit::PastedClip* soundCopy = onTrack(f.a1);
    REQUIRE(pictureCopy != nullptr);
    REQUIRE(soundCopy != nullptr);
    CHECK(pictureCopy->clip.start() == f.at(300));
    CHECK(soundCopy->clip.start() == f.at(300));

    CHECK(pictureCopy->clip.id != picture.clip);
    CHECK(soundCopy->clip.id != sound.clip);
    CHECK(pictureCopy->clip.link.isValid());
    CHECK(pictureCopy->clip.link == soundCopy->clip.link);
    CHECK(pictureCopy->clip.link != original);

    // And they paste, leaving the originals where they were.
    ZARO_REQUIRE_EDIT(f, edit::makePasteClips(f.project, f.sequenceId, copies));
    CHECK(f.layout(f.v1) == "100-150@500");
    CHECK(f.layout(f.v2) == "300-350@500");
    CHECK(f.layout(f.a1) == "100-150@500 300-350@500");
}

TEST_CASE("A duplicate that would land on its original is not made", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);
    CHECK(ui::duplicatesAt(f.project, f.sequenceId, {clip}, clip,
                           MoveTarget{f.v1, f.at(100), f.at(0)})
              .empty());
}

TEST_CASE("A copy that would start before the sequence is left out", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef early = place(f, f.v1, 10, 20);
    const ClipRef late = place(f, f.v2, 100, 20);

    // Dragging `late` back 50 frames carries `early` to -40.
    const auto copies = ui::duplicatesAt(f.project, f.sequenceId, {late, early}, late,
                                         MoveTarget{f.v2, f.at(50), f.at(-50)});
    REQUIRE(copies.size() == 1);
    CHECK(copies.front().track == f.v2);
    CHECK(copies.front().clip.start() == f.at(50));
}

// --- Trimming ---------------------------------------------------------------

TEST_CASE("A clip's edges are its start and the frame after its last", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    CHECK(ui::edgeAt(f.sequence(), clip, edit::Edge::In) == f.at(100));
    CHECK(ui::edgeAt(f.sequence(), clip, edit::Edge::Out) == f.at(150));
    const ClipRef missing{f.v1, f.project.ids().next<model::ClipTag>()};
    CHECK_FALSE(ui::edgeAt(f.sequence(), missing, edit::Edge::In).has_value());
}

TEST_CASE("Trimming one of a set trims the set, unless it ripples", "[ui][drag]") {
    testing::Fixture f;
    const ClipRef first = place(f, f.v1, 100, 50);
    place(f, f.v1, 200, 50);  // after it on V1, for the ripple to move
    const ClipRef other = place(f, f.v2, 100, 50);
    const std::vector<ClipRef> selection{first, other};

    SECTION("a plain trim reaches every selected clip") {
        ZARO_REQUIRE_EDIT(f, ui::trimEdit(f.project, f.sequenceId, selection, first,
                                          edit::Edge::Out, f.at(-10), false));
        CHECK(f.layout(f.v1) == "100-140@500 200-250@500");
        CHECK(f.layout(f.v2) == "100-140@500");
    }

    SECTION("a ripple trim is this clip, and closes the gap") {
        ZARO_REQUIRE_EDIT(f, ui::trimEdit(f.project, f.sequenceId, selection, first,
                                          edit::Edge::Out, f.at(-10), true));
        CHECK(f.layout(f.v1) == "100-140@500 190-240@500");
        // Still selected, but not trimmed.
        CHECK(f.layout(f.v2) == "100-150@500");
    }

    SECTION("alone, it is just this clip") {
        ZARO_REQUIRE_EDIT(f, ui::trimEdit(f.project, f.sequenceId, {first}, first, edit::Edge::In,
                                          f.at(10), false));
        CHECK(f.layout(f.v1) == "110-150@510 200-250@500");
        CHECK(f.layout(f.v2) == "100-150@500");
    }
}
