// CMX 3600 edit decision lists.

#include <string>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/io/Edl.h"
#include "zaro/core/time/Timecode.h"

#include "ModelFixtures.h"

using namespace zaro;
using zaro::testing::Fixture;

namespace {

/// The list read back at the format it says it was written at.
Result<model::Project> roundTrip(const std::string& text) {
    const auto format = io::statedEdlFormat(text);
    REQUIRE(format.has_value());
    return io::readEdl(text, *format);
}

/// How many times `needle` occurs in `text`.
std::size_t count(const std::string& text, const std::string& needle) {
    std::size_t found = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos;
         at = text.find(needle, at + needle.size())) {
        ++found;
    }
    return found;
}

/// `start-end@source` for each clip of a track, as `Fixture::layout` does.
std::string layoutOf(const model::Track& track) {
    std::string out;
    for (const model::Clip& c : track.clips()) {
        if (!out.empty()) {
            out += " ";
        }
        out += std::to_string(c.start().frames()) + "-" +
               std::to_string(c.endExclusive().frames()) + "@" +
               std::to_string(c.sourceRange.start().frames());
    }
    return out;
}

}  // namespace

TEST_CASE("A cut is written in the columns CMX 3600 lays out", "[io][edl]") {
    // What a conform actually reads, character for character: a list is
    // parsed by programs older than most of the people using them.
    Fixture f;
    f.sequence().setStartTime(time::RationalTime{90000, time::rates::fps25});
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(0, 50, 500))));

    const auto text = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(text);
    CHECK(text->rfind("TITLE: Sequence 01\r\nFCM: NON-DROP FRAME\r\n", 0) == 0);
    CHECK(text->find("001  AX       V     C        00:00:20:00 00:00:22:00 01:00:00:00 "
                     "01:00:02:00\r\n") != std::string::npos);
    CHECK(text->find("* SOURCE FILE: /media/long.mov\r\n") != std::string::npos);
}

TEST_CASE("A timeline round trips through an EDL", "[io][edl]") {
    Fixture f;
    f.sequence().setStartTime(time::RationalTime{90000, time::rates::fps25});
    // A picture and its sound, linked, then a shot after a hole.
    model::Clip picture = f.clip(0, 50, 500);
    model::Clip sound = f.clip(0, 50, 500);
    const model::LinkId link = f.project.ids().next<model::LinkTag>();
    picture.link = link;
    sound.link = link;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), picture)));
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.a1), sound)));
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(80, 30, 50, f.shortMedia))));

    const auto text = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(text);
    // Linked picture and sound are one event on both channels, not two.
    CHECK(count(*text, "  B     C  ") == 1);
    CHECK(count(*text, "* FROM CLIP NAME:") == 2);

    const auto back = roundTrip(*text);
    REQUIRE(back);
    const model::Sequence& sequence = back->sequences().front();
    CHECK(sequence.name() == "Sequence 01");
    CHECK(sequence.frameRate() == time::rates::fps25);
    CHECK(sequence.width() == 1920);
    CHECK(sequence.height() == 1080);
    CHECK(sequence.startTime().frames() == 90000);
    REQUIRE(sequence.videoTracks().size() == 1);
    REQUIRE(sequence.audioTracks().size() == 1);

    const model::Track& video = sequence.videoTracks().front();
    CHECK(layoutOf(video) == "0-50@500 80-110@50");
    const model::Track& audio = sequence.audioTracks().front();
    CHECK(layoutOf(audio) == "0-50@500");
    // Together again.
    CHECK(video.clips()[0].link.isValid());
    CHECK(video.clips()[0].link == audio.clips()[0].link);
    CHECK_FALSE(video.clips()[1].link.isValid());
    CHECK(video.clips()[0].name == picture.name);

    REQUIRE(back->media().size() == 2);
    CHECK(back->media()[0].path == "/media/long.mov");
    CHECK(back->media()[1].path == "/media/short.mov");
    CHECK(video.clips()[0].source == audio.clips()[0].source);
}

TEST_CASE("A dissolve is written where a list starts one, and its cut comes back",
          "[io][edl][transition]") {
    // A list's dissolve begins at its edit: the outgoing shot runs on past its
    // out point for the length of it. This model keeps the cut inside the span
    // instead, so a centred span is written starting where the blend starts,
    // and the cut rides in a comment.
    Fixture f;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(0, 50, 500))));
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(50, 50, 500))));
    REQUIRE(f.run(edit::makeAddCrossDissolve(f.project, f.on(f.v1), f.at(50), f.at(20))));
    const time::TimeRange wanted = f.track(f.v1).transitions().front().range;
    REQUIRE(wanted.start().frames() == 40);

    const auto text = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(text);
    // The outgoing shot held where the blend starts, then the incoming one
    // from there, under one number: frame 40 of the first is 540 of its
    // source, and of the second 490.
    CHECK(text->find("002  AX       V     C        00:00:21:15 00:00:21:15 00:00:01:15 "
                     "00:00:01:15\r\n002  AX       V     D    020 00:00:19:15 00:00:22:00 "
                     "00:00:01:15 00:00:04:00\r\n") != std::string::npos);
    CHECK(text->find("* ZARO: cut=10\r\n") != std::string::npos);

    const auto back = roundTrip(*text);
    REQUIRE(back);
    const model::Track& video = back->sequences().front().videoTracks().front();
    CHECK(layoutOf(video) == "0-50@500 50-100@500");
    REQUIRE(video.transitions().size() == 1);
    const model::Transition& span = video.transitions().front();
    CHECK(span.range.start().frames() == 40);
    CHECK(span.range.duration().frames() == 20);
    CHECK(span.from == video.clips()[0].id);
    CHECK(span.to == video.clips()[1].id);
    CHECK(span.kind == model::TransitionKind::CrossDissolve);
}

TEST_CASE("A wipe keeps what only this program knows about it", "[io][edl][transition]") {
    Fixture f;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(0, 50, 500))));
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(50, 50, 500))));
    REQUIRE(f.run(edit::makeAddCrossDissolve(f.project, f.on(f.v1), f.at(50), f.at(20))));
    edit::TransitionSettings settings;
    settings.kind = model::TransitionKind::Wipe;
    settings.direction = model::TransitionDirection::Left;
    settings.softness = 0.25;
    settings.easing = model::TransitionEasing::Out;
    REQUIRE(f.run(edit::makeSetTransitionSettings(
        f.project, f.on(f.v1), f.track(f.v1).transitions().front().id, settings)));

    const auto text = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(text);
    // The format's own word for it, for every other reader.
    CHECK(text->find("  V     W001 020 ") != std::string::npos);

    const auto back = roundTrip(*text);
    REQUIRE(back);
    const model::Track& video = back->sequences().front().videoTracks().front();
    REQUIRE(video.transitions().size() == 1);
    const model::Transition& span = video.transitions().front();
    CHECK(span.kind == model::TransitionKind::Wipe);
    CHECK(span.direction == model::TransitionDirection::Left);
    CHECK(span.softness == Catch::Approx(0.25));
    CHECK(span.easing == model::TransitionEasing::Out);
    CHECK(span.range.start().frames() == 40);
    CHECK(layoutOf(video) == "0-50@500 50-100@500");
}

TEST_CASE("A dissolve from another program starts at its edit", "[io][edl][transition]") {
    // No comment from this program, so nothing says where a cut was: the
    // incoming shot begins where the blend does, as a list means it.
    const std::string text =
        "TITLE: Reel one\n"
        "FCM: NON-DROP FRAME\n"
        "\n"
        "001  A001     V     C        01:00:00:00 01:00:05:00 01:00:00:00 01:00:05:00\n"
        "002  A001     V     C        01:00:05:00 01:00:05:00 01:00:05:00 01:00:05:00\n"
        "002  B002     V     D    025 02:00:10:00 02:00:15:00 01:00:05:00 01:00:10:00\n"
        "* FROM CLIP NAME: one.mov\n"
        "* TO CLIP NAME: two.mov\n";
    CHECK_FALSE(io::statedEdlFormat(text).has_value());

    const auto back = io::readEdl(text, io::EdlFormat{time::rates::fps25, 1280, 720});
    REQUIRE(back);
    const model::Sequence& sequence = back->sequences().front();
    CHECK(sequence.name() == "Reel one");
    CHECK(sequence.width() == 1280);
    // The hour the first event falls in.
    CHECK(sequence.startTime().frames() == 90000);
    const model::Track& video = sequence.videoTracks().front();
    CHECK(layoutOf(video) == "0-125@90000 125-250@180250");
    REQUIRE(video.transitions().size() == 1);
    CHECK(video.transitions().front().range.start().frames() == 125);
    CHECK(video.transitions().front().range.duration().frames() == 25);

    // A tape's reel is all the first event names; the second names a file,
    // which relinking can look for beside the list.
    REQUIRE(back->media().size() == 2);
    CHECK(back->media()[0].path == "A001");
    CHECK(back->media()[1].path == "two.mov");
}

TEST_CASE("A drop-frame list is counted as one", "[io][edl]") {
    // At 29.97 the labels skip two at every minute but the tenth, so a shot
    // from 01:00:00;00 to 01:01:00;02 is 1800 frames, not 1802.
    const std::string text =
        "TITLE: Drop\r\n"
        "FCM: DROP FRAME\r\n"
        "\r\n"
        "001  AX       V     C        00:00:00;00 00:01:00;02 01:00:00;00 01:01:00;02\r\n"
        "* FROM CLIP NAME: shot.mov\r\n";
    const auto back = io::readEdl(text, io::EdlFormat{time::rates::fps29_97, 1920, 1080});
    REQUIRE(back);
    const model::Track& video = back->sequences().front().videoTracks().front();
    REQUIRE(video.clips().size() == 1);
    CHECK(video.clips().front().duration().frames() == 1800);
    CHECK(video.clips().front().sourceRange.duration().frames() == 1800);
    CHECK(back->sequences().front().startTime().frames() ==
          *time::framesFromTimecodeString("01:00:00;00", time::rates::fps29_97));

    // And with colons, as some programs write every label: the list's own
    // word for it is what makes it drop frame.
    const std::string colons =
        "TITLE: Drop\r\n"
        "FCM: DROP FRAME\r\n"
        "001  AX       V     C        00:00:00:00 00:01:00:02 01:00:00:00 01:01:00:02\r\n";
    const auto again = io::readEdl(colons, io::EdlFormat{time::rates::fps29_97, 1920, 1080});
    REQUIRE(again);
    CHECK(again->sequences().front().videoTracks().front().clips().front().duration().frames() ==
          1800);
}

TEST_CASE("Sound on a list's second channel lands on the second track", "[io][edl]") {
    const std::string text =
        "TITLE: Sound\n"
        "FCM: NON-DROP FRAME\n"
        "001  AX       A2    C        00:00:00:00 00:00:01:00 01:00:10:00 01:00:11:00\n"
        "* FROM CLIP NAME: room.wav\n"
        "002  AX       AA    C        00:00:01:00 00:00:02:00 01:00:11:00 01:00:12:00\n"
        "* FROM CLIP NAME: room.wav\n";
    const auto back = io::readEdl(text, io::EdlFormat{});
    REQUIRE(back);
    const model::Sequence& sequence = back->sequences().front();
    CHECK(sequence.videoTracks().empty());
    REQUIRE(sequence.audioTracks().size() == 2);
    // Counted from the hour the list starts in, not from its first event:
    // ten seconds of nothing come first.
    CHECK(sequence.startTime().frames() == 90000);
    CHECK(layoutOf(sequence.audioTracks()[0]) == "275-300@25");
    CHECK(layoutOf(sequence.audioTracks()[1]) == "250-275@0 275-300@25");
    // One file, named twice.
    CHECK(back->media().size() == 1);
}

TEST_CASE("What a list has no event for is left out of it", "[io][edl]") {
    // A title has no source to name, and a disabled clip does not play, so
    // writing either would put a shot in the cut that is not in it.
    Fixture f;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(0, 25, 500))));
    model::Clip title = f.clip(25, 25, 0);
    title.source = model::MediaRefId{};
    title.graphic.kind = model::GraphicKind::Text;
    title.graphic.text = "Hello";
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), title)));
    model::Clip off = f.clip(50, 25, 900);
    off.enabled = false;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), off)));

    const auto text = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(text);
    CHECK(count(*text, "* FROM CLIP NAME:") == 1);
    const auto back = roundTrip(*text);
    REQUIRE(back);
    CHECK(layoutOf(back->sequences().front().videoTracks().front()) == "0-25@500");
}

TEST_CASE("A list is written for the picture track asked for", "[io][edl]") {
    Fixture f;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), f.clip(0, 25, 500))));
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v2), f.clip(10, 5, 700))));

    const auto first = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(first);
    CHECK(first->find("00:00:28:00") == std::string::npos);
    const auto second = io::writeEdl(f.project, f.sequenceId, f.v2);
    REQUIRE(second);
    const auto back = roundTrip(*second);
    REQUIRE(back);
    CHECK(layoutOf(back->sequences().front().videoTracks().front()) == "10-15@700");

    // A sound track is not a picture track, and is refused rather than
    // written as nothing.
    CHECK_FALSE(io::writeEdl(f.project, f.sequenceId, f.a1));
}

TEST_CASE("A list says the rate this program wrote it at", "[io][edl]") {
    Fixture f;
    model::Sequence ntsc{f.project.ids().next<model::SequenceTag>(), "NTSC", time::rates::fps29_97};
    ntsc.setSize(720, 480);
    const model::SequenceId id = ntsc.id();
    f.project.addSequence(std::move(ntsc));

    const auto text = io::writeEdl(f.project, id);
    REQUIRE(text);
    const auto format = io::statedEdlFormat(*text);
    REQUIRE(format.has_value());
    CHECK(format->rate == time::rates::fps29_97);
    CHECK(format->width == 720);
    CHECK(format->height == 480);
}

TEST_CASE("A wipe from another program is a wipe here", "[io][edl][transition]") {
    const std::string text =
        "001  AX       V     C        00:00:00:00 00:00:02:00 01:00:00:00 01:00:02:00\n"
        "* FROM CLIP NAME: one.mov\n"
        "002  AX       V     C        00:00:02:00 00:00:02:00 01:00:02:00 01:00:02:00\n"
        "002  AX       V     W001 010 00:00:05:00 00:00:07:00 01:00:02:00 01:00:04:00\n"
        "* FROM CLIP NAME: one.mov\n"
        "* TO CLIP NAME: two.mov\n";
    const auto back = io::readEdl(text, io::EdlFormat{});
    REQUIRE(back);
    const model::Track& video = back->sequences().front().videoTracks().front();
    REQUIRE(video.transitions().size() == 1);
    CHECK(video.transitions().front().kind == model::TransitionKind::Wipe);
    CHECK(video.transitions().front().range.duration().frames() == 10);
}

TEST_CASE("Two events over the same frames keep the first", "[io][edl]") {
    // A hand-edited list, or a program's off-by-one: a track here holds one
    // clip at a time, and an import is the one place the input is somebody
    // else's to get wrong.
    const std::string text =
        "001  AX       V     C        00:00:00:00 00:00:02:00 01:00:00:00 01:00:02:00\n"
        "* FROM CLIP NAME: one.mov\n"
        "002  AX       V     C        00:00:10:00 00:00:12:00 01:00:01:00 01:00:03:00\n"
        "* FROM CLIP NAME: two.mov\n";
    const auto back = io::readEdl(text, io::EdlFormat{});
    REQUIRE(back);
    CHECK(layoutOf(back->sequences().front().videoTracks().front()) == "0-50@0");
}

TEST_CASE("A reversed clip is written over the right frames, forwards", "[io][edl]") {
    // A list says a direction only in an `M2` line, which this program does
    // not read back, so the frames are written as they are in the file.
    Fixture f;
    model::Clip backwards = f.clip(0, 50, 500);
    backwards.reversed = true;
    REQUIRE(f.run(edit::makeOverwrite(f.project, f.on(f.v1), backwards)));
    const auto text = io::writeEdl(f.project, f.sequenceId);
    REQUIRE(text);
    CHECK(text->find(" C        00:00:20:00 00:00:22:00 00:00:00:00 00:00:02:00") !=
          std::string::npos);
}

TEST_CASE("A list with nothing to place is refused", "[io][edl]") {
    CHECK_FALSE(io::readEdl("TITLE: Empty\nFCM: NON-DROP FRAME\n", io::EdlFormat{}));
    CHECK_FALSE(io::readEdl("not a list at all", io::EdlFormat{}));
    // Black is a gap, not a shot.
    CHECK_FALSE(io::readEdl(
        "001  BL       V     C        00:00:00:00 00:00:01:00 01:00:00:00 01:00:01:00\n",
        io::EdlFormat{}));
}
