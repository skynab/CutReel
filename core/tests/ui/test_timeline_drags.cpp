#include <algorithm>
#include <cstdint>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Animation.h"
#include "zaro/ui/TimelineDrags.h"
#include "zaro/ui/TimelineLayout.h"

#include "ModelFixtures.h"

using namespace zaro;
using Catch::Approx;
using edit::ClipRef;
using ui::TimelineLayout;

namespace {

/// The layout the other drag tests use: 26px ruler, 60px picture rows, 50px
/// sound rows, no gaps, and 4px a frame at 25fps from x = 150. Over the
/// fixture's V1, V2 and A1 that puts V2 at 26..86, V1 at 86..146 and A1 at
/// 146..196.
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

/// Put a clip on `track` and say which one it became. Its source starts 500
/// frames in, so source and timeline times cannot be confused.
ClipRef place(testing::Fixture& f, model::TrackId track, std::int64_t start,
              std::int64_t duration) {
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(track), f.clip(start, duration))));
    return ClipRef{track, f.track(track).clipAt(f.at(start))->id};
}

const model::Clip& clipOf(const testing::Fixture& f, const ClipRef& ref) {
    const model::Clip* clip = f.track(ref.track).find(ref.clip);
    REQUIRE(clip != nullptr);
    return *clip;
}

bool same(const ClipRef& a, const ClipRef& b) {
    return a.track == b.track && a.clip == b.clip;
}

bool sameRefs(const std::vector<ClipRef>& got, const std::vector<ClipRef>& wanted) {
    return std::equal(got.begin(), got.end(), wanted.begin(), wanted.end(), same);
}

}  // namespace

// --- A keyframe -------------------------------------------------------------

TEST_CASE("A dragged keyframe lands at the clip's source time under the pointer",
          "[ui][drag][keyframe]") {
    testing::Fixture f;
    // Timeline 100..150, reading source from 500.
    const model::Clip clip = f.clip(100, 50);

    CHECK(ui::keyframeTimeAt(clip, f.at(100)) == f.at(500));
    CHECK(ui::keyframeTimeAt(clip, f.at(110)) == f.at(510));
    CHECK(ui::keyframeTimeAt(clip, f.at(149)) == f.at(549));
}

TEST_CASE("A dragged keyframe stays on the clip's own frames", "[ui][drag][keyframe]") {
    testing::Fixture f;
    const model::Clip clip = f.clip(100, 50);

    SECTION("before the clip, it waits at the first frame") {
        CHECK(ui::keyframeTimeAt(clip, f.at(60)) == f.at(500));
    }
    SECTION("at the clip's end, it stops on the last frame, not the one after") {
        // The end is exclusive. A keyframe there is past anything that samples
        // the curve.
        CHECK(ui::keyframeTimeAt(clip, f.at(150)) == f.at(549));
    }
    SECTION("past the clip, likewise") {
        CHECK(ui::keyframeTimeAt(clip, f.at(400)) == f.at(549));
    }
}

TEST_CASE("A dragged keyframe on a remapped clip is placed without the remap",
          "[ui][drag][keyframe]") {
    // Keyframes are placed against the un-remapped mapping. Reading the time
    // through the remap would put this one at the frozen frame, nowhere near
    // where it was dropped, and nowhere the curve's other keys are measured.
    testing::Fixture f;
    model::Clip clip = f.clip(100, 50);
    model::Curve& remap = clip.animation.curve(model::Param::TimeRemap);
    for (const std::int64_t frame : {500, 549}) {
        model::Keyframe key;
        key.time = f.at(frame);
        key.value = 40.0;  // a freeze on source frame 1000
        remap.set(key);
    }
    REQUIRE(clip.isTimeRemapped());
    REQUIRE(clip.sourceTimeAt(f.at(110)) != f.at(510));

    CHECK(ui::keyframeTimeAt(clip, f.at(110)) == f.at(510));
}

// --- The gain line ----------------------------------------------------------

TEST_CASE("Dragging the gain line of a clip with no gain curve changes its plain gain",
          "[ui][drag][gain]") {
    testing::Fixture f;
    const ClipRef sound = place(f, f.a1, 100, 50);
    REQUIRE(f.run(edit::makeSetClipAudio(f.project, f.on(f.a1), sound.clip, 0.0, 0.3)));

    REQUIRE(f.run(ui::gainEdit(f.project, f.sequenceId, sound, f.at(510), -6.0)));

    const model::Clip& after = clipOf(f, sound);
    CHECK(after.gainDb == Approx(-6.0));
    CHECK(after.pan == Approx(0.3));
    CHECK(after.animation.find(model::Param::GainDb) == nullptr);
}

TEST_CASE("Dragging the gain line of a clip with a gain curve keys it", "[ui][drag][gain]") {
    testing::Fixture f;
    const ClipRef sound = place(f, f.a1, 100, 50);
    REQUIRE(f.run(edit::makeSetKeyframe(f.project, f.on(f.a1), sound.clip, model::Param::GainDb,
                                        f.at(510), 0.0)));

    REQUIRE(f.run(ui::gainEdit(f.project, f.sequenceId, sound, f.at(530), -6.0)));

    const model::Clip& after = clipOf(f, sound);
    const model::Curve* curve = after.animation.find(model::Param::GainDb);
    REQUIRE(curve != nullptr);
    CHECK(curve->size() == 2);
    const model::Keyframe* key = curve->at(f.at(530));
    REQUIRE(key != nullptr);
    CHECK(key->value == Approx(-6.0));
    // The plain gain is what the curve replaced, and is left as it was.
    CHECK(after.gainDb == Approx(0.0));
}

TEST_CASE("Dragging the gain line of a clip that is not there is refused", "[ui][drag][gain]") {
    testing::Fixture f;
    const ClipRef gone{f.a1, f.project.ids().next<model::ClipTag>()};

    const auto built = ui::gainEdit(f.project, f.sequenceId, gone, f.at(510), -6.0);
    REQUIRE_FALSE(built);
    CHECK(built.error().code() == ErrorCode::NotFound);
}

// --- A slip -----------------------------------------------------------------

TEST_CASE("A slip moves the content with the pointer", "[ui][drag][slip]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    SECTION("dragging right shows earlier source") {
        REQUIRE(f.run(ui::slipEdit(f.project, f.sequenceId, clip, f.at(5))));
        CHECK(clipOf(f, clip).sourceRange.start() == f.at(495));
    }
    SECTION("dragging left shows later source") {
        REQUIRE(f.run(ui::slipEdit(f.project, f.sequenceId, clip, f.at(-5))));
        CHECK(clipOf(f, clip).sourceRange.start() == f.at(505));
    }
    // Either way the clip stays where it is on the timeline.
    CHECK(clipOf(f, clip).timelineRange == f.range(100, 50));
}

TEST_CASE("A slip waits for a whole frame", "[ui][drag][slip]") {
    testing::Fixture f;
    const ClipRef clip = place(f, f.v1, 100, 50);

    const auto built = ui::slipEdit(f.project, f.sequenceId, clip, f.at(0));
    REQUIRE_FALSE(built);
    CHECK(built.error().code() == ErrorCode::InvalidData);
    CHECK(clipOf(f, clip).sourceRange.start() == f.at(500));
}

// --- A transition's edge ----------------------------------------------------

TEST_CASE("Dragging a transition's edge moves that edge alone", "[ui][drag][transition]") {
    testing::Fixture f;
    const time::TimeRange span = f.range(95, 10);  // 95..105

    SECTION("the in edge moves the start") {
        const auto moved = ui::transitionRangeAt(span, edit::Edge::In, f.at(90));
        REQUIRE(moved.has_value());
        CHECK(*moved == f.range(90, 15));
    }
    SECTION("the out edge moves the end") {
        const auto moved = ui::transitionRangeAt(span, edit::Edge::Out, f.at(110));
        REQUIRE(moved.has_value());
        CHECK(*moved == f.range(95, 15));
    }
    SECTION("an edge can be dragged inwards") {
        const auto moved = ui::transitionRangeAt(span, edit::Edge::In, f.at(104));
        REQUIRE(moved.has_value());
        CHECK(*moved == f.range(104, 1));
    }
}

TEST_CASE("Dragging a transition's edge asks for nothing when there is nothing to ask",
          "[ui][drag][transition]") {
    testing::Fixture f;
    const time::TimeRange span = f.range(95, 10);  // 95..105

    SECTION("where it already is") {
        CHECK_FALSE(ui::transitionRangeAt(span, edit::Edge::In, f.at(95)).has_value());
        CHECK_FALSE(ui::transitionRangeAt(span, edit::Edge::Out, f.at(105)).has_value());
    }
    SECTION("onto the other edge, leaving no frames") {
        CHECK_FALSE(ui::transitionRangeAt(span, edit::Edge::In, f.at(105)).has_value());
        CHECK_FALSE(ui::transitionRangeAt(span, edit::Edge::Out, f.at(95)).has_value());
    }
    SECTION("past the other edge") {
        CHECK_FALSE(ui::transitionRangeAt(span, edit::Edge::In, f.at(120)).has_value());
        CHECK_FALSE(ui::transitionRangeAt(span, edit::Edge::Out, f.at(80)).has_value());
    }
}

// --- The rubber band --------------------------------------------------------

namespace {

/// Three clips the band tests aim at. V1 and A1 at frames 20..60 (x 230..390),
/// V2 at frames 100..140 (x 550..710).
struct BandScene {
    testing::Fixture f;
    ClipRef v1;
    ClipRef a1;
    ClipRef v2;

    BandScene() {
        v1 = place(f, f.v1, 20, 40);
        a1 = place(f, f.a1, 20, 40);
        v2 = place(f, f.v2, 100, 40);
    }

    /// A band over V1 and A1 at frames 12..37, clear of V2 in both directions.
    [[nodiscard]] std::vector<ClipRef> lowBand(const std::vector<ClipRef>& current,
                                               bool adding) const {
        return ui::bandSelection(f.sequence(), makeLayout(), current, 200, 170, 300, 90, adding);
    }
};

}  // namespace

TEST_CASE("A band selects every clip it touches, in place of the selection", "[ui][drag][band]") {
    BandScene scene;

    const auto picked = scene.lowBand({scene.v2}, false);

    CHECK(sameRefs(picked, {scene.v1, scene.a1}));
}

TEST_CASE("A band with Shift adds to the selection and keeps its primary", "[ui][drag][band]") {
    BandScene scene;

    SECTION("what it touches goes after what was there") {
        CHECK(sameRefs(scene.lowBand({scene.v2}, true), {scene.v2, scene.v1, scene.a1}));
    }
    SECTION("a clip already selected keeps its place and is not listed twice") {
        CHECK(sameRefs(scene.lowBand({scene.a1, scene.v2}, true), {scene.a1, scene.v2, scene.v1}));
    }
}

TEST_CASE("A band that touches nothing", "[ui][drag][band]") {
    BandScene scene;
    // Never leaves the track headers, which is not a selection gesture.
    const auto inHeaders = [&](bool adding) {
        return ui::bandSelection(scene.f.sequence(), makeLayout(), {scene.v2}, 10, 30, 120, 190,
                                 adding);
    };

    SECTION("clears the selection") {
        CHECK(inHeaders(false).empty());
    }
    SECTION("with Shift, leaves it alone") {
        CHECK(sameRefs(inHeaders(true), {scene.v2}));
    }
}
