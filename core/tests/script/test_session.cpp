#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/script/Session.h"

#include "ModelFixtures.h"

using namespace zaro;
using Json = nlohmann::json;

namespace {

/// A file with picture and sound, four seconds at 25fps, whatever path it is
/// asked about.
Result<media::MediaInfo> fakeProbe(const std::string& /*path*/) {
    media::MediaInfo info;
    info.duration = time::Rational{4, 1};
    media::VideoStreamInfo video;
    video.width = 1920;
    video.height = 1080;
    video.frameRate = time::rates::fps25;
    video.duration = info.duration;
    info.videoStreams.push_back(video);
    info.audioStreams.push_back(media::AudioStreamInfo{});
    return info;
}

std::string idOf(std::string_view kind, std::uint64_t value) {
    return std::string{kind} + "-" + std::to_string(value);
}

Json at(std::int64_t frames, const char* rate = "25") {
    return Json{{"frames", frames}, {"rate", rate}};
}

/// The fixture's project -- V1, V2 and A1 at 25fps, a long and a short
/// picture-only file -- with a session over it.
struct Scripted {
    testing::Fixture f;
    script::Session session;
    std::int64_t next{0};

    explicit Scripted(std::optional<script::ProjectFile> file = std::nullopt)
        : session{f.project, f.stack, fakeProbe, std::move(file)} {}

    Json call(const std::string& method, const Json& params = Json::object()) {
        const Json request{
            {"jsonrpc", "2.0"}, {"id", ++next}, {"method", method}, {"params", params}};
        return Json::parse(session.handle(request.dump()));
    }
    /// The result, failing the test if there was none.
    Json ok(const std::string& method, const Json& params = Json::object()) {
        const Json reply = call(method, params);
        INFO(method << " answered " << reply.dump());
        REQUIRE(reply.contains("result"));
        return reply.at("result");
    }
    /// The contract's name for the error, failing the test if there was none.
    std::string fails(const std::string& method, const Json& params = Json::object()) {
        const Json reply = call(method, params);
        INFO(method << " answered " << reply.dump());
        REQUIRE(reply.contains("error"));
        return reply.at("error").at("data").at("code").get<std::string>();
    }

    [[nodiscard]] std::string sequence() const { return idOf("sequence", f.sequenceId.value()); }
    [[nodiscard]] std::string track(model::TrackId id) const { return idOf("track", id.value()); }
    [[nodiscard]] std::string longMedia() const { return idOf("media", f.longMedia.value()); }
    [[nodiscard]] std::string shortMedia() const { return idOf("media", f.shortMedia.value()); }

    /// Put `duration` frames of the long file on V1 at `start`, reading from
    /// frame 500 of it so a dissolve has handles either side.
    std::string place(std::int64_t start, std::int64_t duration, model::TrackId track = {}) {
        return ok("clips.place", {{"sequence", sequence()},
                                  {"track", this->track(track.isValid() ? track : f.v1)},
                                  {"media", longMedia()},
                                  {"at", at(start)},
                                  {"sourceIn", at(500)},
                                  {"duration", at(duration)}})
            .at("clip")
            .get<std::string>();
    }

    [[nodiscard]] const model::Clip* clip(const std::string& id) const {
        const model::ClipId wanted{std::stoull(id.substr(id.find('-') + 1))};
        return model::findClip(f.sequence(), wanted);
    }
};

}  // namespace

// --- The contract -----------------------------------------------------------

TEST_CASE("The contract matches its checked-in copy", "[script][contract]") {
    // The catalogue is what scripts are written against. Changing a method's
    // name or parameters breaks them, so it has to be done on purpose: refresh
    // the copy with `cutreel-script --contract > core/tests/script/contract.json`
    // and raise the version in the same commit -- the minor one if the change
    // only adds, the major one if it does anything else.
    std::ifstream in{ZARO_SCRIPT_CONTRACT, std::ios::binary};
    REQUIRE(in.good());
    std::stringstream text;
    text << in.rdbuf();
    std::string checkedIn = text.str();
    std::erase(checkedIn, '\r');

    CHECK(script::contract() == checkedIn);
}

TEST_CASE("api.methods lists the same catalogue the contract does", "[script][contract]") {
    Scripted s;
    const Json methods = s.ok("api.methods").at("methods");
    const Json contract = Json::parse(script::contract());

    CHECK(methods == contract.at("methods"));
    CHECK(s.ok("api.version") == contract.at("version"));
}

// --- The protocol -----------------------------------------------------------

TEST_CASE("A request that is not JSON is answered with a parse error", "[script][protocol]") {
    Scripted s;
    const Json reply = Json::parse(s.session.handle("{not json"));

    CHECK(reply.at("id").is_null());
    CHECK(reply.at("error").at("code") == -32700);
    CHECK(reply.at("error").at("data").at("code") == "parse-error");
    CHECK(s.session.anyFailed());
}

TEST_CASE("A request has to say it is JSON-RPC 2.0", "[script][protocol]") {
    Scripted s;
    const Json reply = Json::parse(s.session.handle(R"({"id": 1, "method": "api.version"})"));

    CHECK(reply.at("id") == 1);
    CHECK(reply.at("error").at("data").at("code") == "invalid-request");
}

TEST_CASE("A method that does not exist is method-not-found", "[script][protocol]") {
    Scripted s;
    CHECK(s.fails("clips.teleport") == "method-not-found");
}

TEST_CASE("A notification is never answered, even when it fails", "[script][protocol]") {
    Scripted s;

    CHECK(s.session.handle(R"({"jsonrpc": "2.0", "method": "api.version"})").empty());
    CHECK_FALSE(s.session.anyFailed());

    CHECK(s.session.handle(R"({"jsonrpc": "2.0", "method": "clips.teleport"})").empty());
    CHECK(s.session.anyFailed());
}

TEST_CASE("A batch is answered as a batch, leaving out its notifications", "[script][protocol]") {
    Scripted s;
    const Json replies = Json::parse(s.session.handle(
        R"([{"jsonrpc": "2.0", "id": "a", "method": "api.version"},
            {"jsonrpc": "2.0", "method": "api.version"},
            {"jsonrpc": "2.0", "id": "b", "method": "clips.teleport"}])"));

    REQUIRE(replies.is_array());
    REQUIRE(replies.size() == 2);
    CHECK(replies.at(0).at("id") == "a");
    CHECK(replies.at(0).contains("result"));
    CHECK(replies.at(1).at("id") == "b");
    CHECK(replies.at(1).contains("error"));
}

TEST_CASE("Parameters are checked against what the method declares", "[script][protocol]") {
    Scripted s;
    const std::string clip = s.place(0, 50);
    const Json good{{"sequence", s.sequence()}, {"clip", clip}, {"enabled", false}};

    SECTION("one it does not take") {
        Json params = good;
        params["colour"] = 3;
        CHECK(s.fails("clips.setEnabled", params) == "invalid-params");
    }
    SECTION("one it needs, missing") {
        Json params = good;
        params.erase("enabled");
        CHECK(s.fails("clips.setEnabled", params) == "invalid-params");
    }
    SECTION("one of the wrong type") {
        Json params = good;
        params["enabled"] = "no";
        CHECK(s.fails("clips.setEnabled", params) == "invalid-params");
    }
    SECTION("an id of the wrong kind") {
        Json params = good;
        params["clip"] = s.track(s.f.v1);
        CHECK(s.fails("clips.setEnabled", params) == "invalid-params");
    }
    SECTION("by position rather than by name") {
        CHECK(s.fails("clips.setEnabled", Json::array({s.sequence(), clip, false})) ==
              "invalid-params");
    }
    SECTION("all of them right") {
        s.ok("clips.setEnabled", good);
        CHECK_FALSE(s.clip(clip)->enabled);
    }
}

TEST_CASE("A time between two of the sequence's frames is refused, not rounded",
          "[script][protocol]") {
    Scripted s;
    const std::string clip = s.place(0, 50);

    SECTION("between frames") {
        CHECK(s.fails("clips.move",
                      {{"sequence", s.sequence()}, {"clip", clip}, {"to", at(1, "30")}}) ==
              "invalid-params");
        CHECK(s.clip(clip)->start() == s.f.at(0));
    }
    SECTION("at another rate, but on a frame") {
        s.ok("clips.move", {{"sequence", s.sequence()}, {"clip", clip}, {"to", at(20, "50")}});
        CHECK(s.clip(clip)->start() == s.f.at(10));
    }
}

// --- Clips ------------------------------------------------------------------

TEST_CASE("clips.place puts part of a file on a track", "[script][clips]") {
    Scripted s;
    const std::string clip = s.place(100, 50);

    const model::Clip* placed = s.clip(clip);
    REQUIRE(placed != nullptr);
    CHECK(placed->timelineRange == s.f.range(100, 50));
    CHECK(placed->sourceRange == s.f.range(500, 50));
    CHECK(placed->source == s.f.longMedia);
    CHECK(s.f.track(s.f.v1).find(placed->id) != nullptr);
}

TEST_CASE("clips.place in insert mode pushes what is there later", "[script][clips]") {
    Scripted s;
    const std::string first = s.place(0, 50);
    s.ok("clips.place", {{"sequence", s.sequence()},
                         {"track", s.track(s.f.v1)},
                         {"media", s.longMedia()},
                         {"at", at(0)},
                         {"duration", at(20)},
                         {"mode", "insert"}});

    CHECK(s.clip(first)->start() == s.f.at(20));
}

TEST_CASE("clips.place refuses what a track cannot carry", "[script][clips]") {
    Scripted s;

    SECTION("a file with no sound on an audio track") {
        CHECK(s.fails("clips.place", {{"sequence", s.sequence()},
                                      {"track", s.track(s.f.a1)},
                                      {"media", s.longMedia()},
                                      {"at", at(0)}}) == "invalid-data");
    }
    SECTION("more than the file holds") {
        CHECK(s.fails("clips.place", {{"sequence", s.sequence()},
                                      {"track", s.track(s.f.v1)},
                                      {"media", s.shortMedia()},
                                      {"at", at(0)},
                                      {"duration", at(120)}}) == "invalid-data");
    }
    CHECK(s.f.track(s.f.v1).clips().empty());
    CHECK(s.f.track(s.f.a1).clips().empty());
}

TEST_CASE("clips.move, trim, razor and remove edit the clips they name", "[script][clips]") {
    Scripted s;
    const std::string clip = s.place(0, 50);

    SECTION("move to another track") {
        s.ok("clips.move", {{"sequence", s.sequence()},
                            {"clip", clip},
                            {"to", at(30)},
                            {"track", s.track(s.f.v2)}});
        CHECK(s.f.track(s.f.v2).find(s.clip(clip)->id) != nullptr);
        CHECK(s.clip(clip)->start() == s.f.at(30));
    }
    SECTION("trim the out edge") {
        s.ok("clips.trim",
             {{"sequence", s.sequence()}, {"clip", clip}, {"edge", "out"}, {"delta", at(-10)}});
        CHECK(s.clip(clip)->timelineRange == s.f.range(0, 40));
    }
    SECTION("razor, answering both halves") {
        const Json halves =
            s.ok("clips.razor",
                 {{"sequence", s.sequence()}, {"track", s.track(s.f.v1)}, {"at", at(20)}})
                .at("clips");
        REQUIRE(halves.size() == 2);
        CHECK(halves.at(0) == clip);
        CHECK(s.clip(halves.at(0).get<std::string>())->timelineRange == s.f.range(0, 20));
        CHECK(s.clip(halves.at(1).get<std::string>())->timelineRange == s.f.range(20, 30));
    }
    SECTION("remove with ripple closes the gap") {
        const std::string after = s.place(50, 25);
        s.ok("clips.remove", {{"sequence", s.sequence()}, {"clips", {clip}}, {"ripple", true}});
        CHECK(s.clip(clip) == nullptr);
        CHECK(s.clip(after)->start() == s.f.at(0));
    }
}

TEST_CASE("A refusal from the edit itself carries the core's reason", "[script][clips]") {
    Scripted s;
    s.place(0, 50);

    CHECK(s.fails("clips.razor",
                  {{"sequence", s.sequence()}, {"track", s.track(s.f.v1)}, {"at", at(80)}}) ==
          "not-found");
    CHECK(s.fails("clips.link", {{"sequence", s.sequence()}, {"clips", {s.place(60, 10)}}}) ==
          "invalid-data");
}

TEST_CASE("clips.link and unlink join and part clips", "[script][clips]") {
    Scripted s;
    const std::string picture = s.place(0, 50);
    const std::string other = s.place(0, 50, s.f.v2);

    // An array said as one: two strings in braces would read as a key and its
    // value.
    s.ok("clips.link", {{"sequence", s.sequence()}, {"clips", Json::array({picture, other})}});
    CHECK(s.clip(picture)->link.isValid());
    CHECK(s.clip(picture)->link == s.clip(other)->link);

    s.ok("clips.unlink", {{"sequence", s.sequence()}, {"clip", picture}});
    CHECK_FALSE(s.clip(picture)->link.isValid());
    CHECK_FALSE(s.clip(other)->link.isValid());
}

// --- Markers, transitions, tracks, sequences, media -------------------------

TEST_CASE("Markers are added, updated in part and removed", "[script][markers]") {
    Scripted s;
    const std::string marker =
        s.ok("markers.add", {{"sequence", s.sequence()}, {"at", at(40)}, {"name", "Cut here"}})
            .at("marker")
            .get<std::string>();
    REQUIRE(s.f.sequence().markers().size() == 1);
    CHECK(s.f.sequence().markers().front().range.start() == s.f.at(40));

    s.ok("markers.update", {{"sequence", s.sequence()}, {"marker", marker}, {"note", "Too long"}});
    CHECK(s.f.sequence().markers().front().name == "Cut here");
    CHECK(s.f.sequence().markers().front().note == "Too long");

    s.ok("markers.remove", {{"sequence", s.sequence()}, {"marker", marker}});
    CHECK(s.f.sequence().markers().empty());
}

TEST_CASE("A dissolve is added across a cut and removed", "[script][transitions]") {
    Scripted s;
    s.place(0, 50);
    s.place(50, 50);

    const std::string dissolve = s.ok("transitions.addDissolve", {{"sequence", s.sequence()},
                                                                  {"track", s.track(s.f.v1)},
                                                                  {"at", at(50)},
                                                                  {"duration", at(10)}})
                                     .at("transition")
                                     .get<std::string>();
    REQUIRE(s.f.track(s.f.v1).transitions().size() == 1);
    CHECK(idOf("transition", s.f.track(s.f.v1).transitions().front().id.value()) == dissolve);

    s.ok("transitions.remove", {{"sequence", s.sequence()}, {"transition", dissolve}});
    CHECK(s.f.track(s.f.v1).transitions().empty());
}

TEST_CASE("Sequences and tracks are made and removed", "[script][tracks]") {
    Scripted s;
    const std::string sequence =
        s.ok("sequences.create",
             {{"name", "Trailer"}, {"rate", "30000/1001"}, {"width", 1280}, {"height", 720}})
            .at("sequence")
            .get<std::string>();
    const std::string track =
        s.ok("tracks.add", {{"sequence", sequence}, {"kind", "audio"}, {"name", "Music"}})
            .at("track")
            .get<std::string>();

    const model::Sequence& made = s.f.project.sequences().back();
    CHECK(idOf("sequence", made.id().value()) == sequence);
    CHECK(made.frameRate() == time::rates::fps29_97);
    CHECK(made.width() == 1280);
    REQUIRE(made.audioTracks().size() == 1);
    CHECK(made.audioTracks().front().name() == "Music");
    CHECK(idOf("track", made.audioTracks().front().id().value()) == track);

    s.ok("tracks.remove", {{"sequence", sequence}, {"track", track}});
    CHECK(s.f.project.sequences().back().audioTracks().empty());
}

TEST_CASE("media.import reads the file through the session's prober", "[script][media]") {
    SECTION("with one") {
        Scripted s;
        const Json media = s.ok("media.import", {{"path", "/footage/A001.mov"}});
        CHECK(media.at("name") == "A001.mov");
        CHECK(media.at("hasPicture") == true);
        CHECK(media.at("hasSound") == true);
        CHECK(media.at("duration") == at(100));

        // A file with sound can go on a sound track.
        s.ok("clips.place", {{"sequence", s.sequence()},
                             {"track", s.track(s.f.a1)},
                             {"media", media.at("id")},
                             {"at", at(0)}});
        CHECK(s.f.track(s.f.a1).clips().size() == 1);
    }
    SECTION("without one") {
        testing::Fixture f;
        script::Session session{f.project, f.stack, nullptr};
        const Json reply = Json::parse(session.handle(
            R"({"jsonrpc": "2.0", "id": 1, "method": "media.import", "params": {"path": "x.mov"}})"));
        CHECK(reply.at("error").at("data").at("code") == "unsupported");
    }
}

TEST_CASE("project.describe answers in the contract's shapes", "[script][project]") {
    Scripted s;
    const std::string clip = s.place(25, 50);
    const Json described = s.ok("project.describe");

    REQUIRE(described.at("sequences").size() == 1);
    const Json& sequence = described.at("sequences").at(0);
    CHECK(sequence.at("id") == s.sequence());
    CHECK(sequence.at("rate") == "25");
    CHECK(sequence.at("duration") == at(75));

    const Json& v1 = sequence.at("tracks").at(0);
    CHECK(v1.at("kind") == "video");
    REQUIRE(v1.at("clips").size() == 1);
    const Json& placed = v1.at("clips").at(0);
    CHECK(placed.at("id") == clip);
    CHECK(placed.at("start") == at(25));
    CHECK(placed.at("duration") == at(50));
    CHECK(placed.at("sourceStart") == at(500));
    CHECK(placed.at("link").is_null());
    CHECK(described.at("media").size() == 2);
}

// --- Undo and transactions --------------------------------------------------

TEST_CASE("Outside a transaction every call is its own undo step", "[script][undo]") {
    // Two moves of one clip: the edit a drag merges, three hundred steps into
    // one. Two calls in a script are two decisions, and stay two.
    Scripted s;
    const std::string clip = s.place(0, 50);
    const std::size_t before = s.f.stack.position();

    s.ok("clips.move", {{"sequence", s.sequence()}, {"clip", clip}, {"to", at(10)}});
    s.ok("clips.move", {{"sequence", s.sequence()}, {"clip", clip}, {"to", at(20)}});

    CHECK(s.f.stack.position() == before + 2);
}

TEST_CASE("A committed transaction is one undo step", "[script][undo]") {
    Scripted s;
    const std::size_t before = s.f.stack.position();

    s.ok("transaction.begin");
    s.place(0, 50);
    s.place(50, 50);
    s.ok("markers.add", {{"sequence", s.sequence()}, {"at", at(10)}});
    s.ok("transaction.commit");

    CHECK(s.f.stack.position() == before + 1);
    REQUIRE(s.f.stack.undo(s.f.project));
    CHECK(s.f.track(s.f.v1).clips().empty());
    CHECK(s.f.sequence().markers().empty());
}

TEST_CASE("A transaction that imports and places is still one undo step", "[script][undo]") {
    Scripted s;
    const model::Project before = s.f.project;
    const std::size_t position = s.f.stack.position();

    s.ok("transaction.begin");
    const Json media = s.ok("media.import", {{"path", "/footage/C003.mov"}});
    s.ok("clips.place", {{"sequence", s.sequence()},
                         {"track", s.track(s.f.v1)},
                         {"media", media.at("id")},
                         {"at", at(0)}});
    s.ok("transaction.commit");

    CHECK(s.f.stack.position() == position + 1);
    REQUIRE(s.f.stack.undo(s.f.project));
    CHECK(s.f.project == before);
}

TEST_CASE("An aborted transaction leaves the project as it found it", "[script][undo]") {
    Scripted s;
    s.place(0, 50);
    const model::Project before = s.f.project;

    s.ok("transaction.begin");
    // Media and a sequence edit: a project edit and a sequence edit, which no
    // merge can combine.
    const Json media = s.ok("media.import", {{"path", "/footage/B002.mov"}});
    s.ok("clips.place", {{"sequence", s.sequence()},
                         {"track", s.track(s.f.v2)},
                         {"media", media.at("id")},
                         {"at", at(0)}});

    SECTION("by asking") {
        s.ok("transaction.abort");
    }
    SECTION("by ending without committing") {
        s.session.abortTransaction();
    }
    CHECK_FALSE(s.session.inTransaction());
    CHECK(s.f.project == before);
}

TEST_CASE("Transactions refuse what their state does not allow", "[script][undo]") {
    Scripted s;

    CHECK(s.fails("transaction.commit") == "invalid-state");
    CHECK(s.fails("transaction.abort") == "invalid-state");
    s.ok("transaction.begin");
    CHECK(s.fails("transaction.begin") == "invalid-state");
}

// --- The project file -------------------------------------------------------

TEST_CASE("project.open and project.save need a session that owns the file", "[script][project]") {
    SECTION("without one") {
        Scripted s;
        CHECK(s.fails("project.save", {{"path", "x.cutreel"}}) == "unsupported");
    }
    SECTION("with one") {
        const std::string path = std::string{ZARO_SCRATCH_DIR} + "/script_session.cutreel";
        Scripted s{script::ProjectFile{}};
        CHECK(s.fails("project.save") == "invalid-params");  // nowhere to save yet

        s.place(0, 50);
        CHECK(s.ok("project.save", {{"path", path}}).at("path") == path);
        CHECK(s.session.file()->path == path);

        const model::Project saved = s.f.project;
        s.place(60, 10);
        s.ok("project.open", {{"path", path}});
        CHECK(s.f.project == saved);
        CHECK_FALSE(s.f.stack.canUndo());
    }
}

// --- Version 1.1: what clips, tracks and transitions are set to -------------

namespace {

/// The options an `enum:` parameter of a method declares, read from the
/// contract the way a script would read them.
std::vector<std::string> optionsOf(const std::string& method, const std::string& param) {
    const Json contract = Json::parse(script::contract());
    for (const Json& each : contract.at("methods")) {
        if (each.at("name") != method) {
            continue;
        }
        for (const Json& declared : each.at("params")) {
            if (declared.at("name") != param) {
                continue;
            }
            std::string type = declared.at("type").get<std::string>();
            REQUIRE(type.starts_with("enum:"));
            type = type.substr(5);
            std::vector<std::string> out;
            std::size_t from = 0;
            for (std::size_t bar = type.find('|'); bar != std::string::npos;
                 from = bar + 1, bar = type.find('|', from)) {
                out.push_back(type.substr(from, bar - from));
            }
            out.push_back(type.substr(from));
            return out;
        }
    }
    FAIL("no parameter " << param << " on " << method);
    return {};
}

}  // namespace

TEST_CASE("clips.setTransform changes what it is given and nothing else", "[script][clips]") {
    Scripted s;
    const std::string clip = s.place(0, 50);
    const Json target{{"sequence", s.sequence()}, {"clip", clip}};

    Json params = target;
    params["scaleX"] = 1.5;
    params["opacity"] = 0.5;
    s.ok("clips.setTransform", params);
    const model::Transform& transform = s.clip(clip)->transform;
    CHECK(transform.scaleX == 1.5);
    CHECK(transform.opacity == 0.5);
    CHECK(transform.scaleY == 1.0);
    CHECK(transform.positionX == 0.0);

    SECTION("nothing to change is refused, not made an empty undo step") {
        const std::size_t position = s.f.stack.position();
        CHECK(s.fails("clips.setTransform", target) == "invalid-params");
        CHECK(s.f.stack.position() == position);
    }
    SECTION("an opacity out of range is refused") {
        Json bad = target;
        bad["opacity"] = 2;
        CHECK(s.fails("clips.setTransform", bad) == "invalid-params");
    }
}

TEST_CASE("clips.setBlendMode and clips.setAudio", "[script][clips]") {
    Scripted s;
    const Json media = s.ok("media.import", {{"path", "/footage/D004.mov"}});
    const std::string sound = s.ok("clips.place", {{"sequence", s.sequence()},
                                                   {"track", s.track(s.f.a1)},
                                                   {"media", media.at("id")},
                                                   {"at", at(0)}})
                                  .at("clip")
                                  .get<std::string>();
    const std::string picture = s.place(0, 50);

    s.ok("clips.setBlendMode",
         {{"sequence", s.sequence()}, {"clip", picture}, {"mode", "multiply"}});
    CHECK(s.clip(picture)->blend == model::BlendMode::Multiply);

    s.ok("clips.setAudio", {{"sequence", s.sequence()}, {"clip", sound}, {"pan", -0.5}});
    s.ok("clips.setAudio", {{"sequence", s.sequence()}, {"clip", sound}, {"gainDb", -6}});
    CHECK(s.clip(sound)->gainDb == -6.0);
    CHECK(s.clip(sound)->pan == -0.5);  // kept, because it was not given

    CHECK(s.fails("clips.setAudio", {{"sequence", s.sequence()}, {"clip", sound}, {"pan", 2}}) ==
          "invalid-params");
}

TEST_CASE("Effects are added, changed and removed by their place in the stack",
          "[script][effects]") {
    Scripted s;
    const std::string clip = s.place(0, 50);
    const Json target{{"sequence", s.sequence()}, {"clip", clip}};
    const auto with = [&](Json extra) {
        Json params = target;
        params.update(extra);
        return params;
    };

    CHECK(s.ok("effects.add", with({{"kind", "blur"}, {"values", {{"radius", 4}}}})).at("index") ==
          0);
    CHECK(s.ok("effects.add", with({{"kind", "sharpen"}})).at("index") == 1);
    REQUIRE(s.clip(clip)->effects.size() == 2);
    CHECK(s.clip(clip)->effects.at(0).value(model::EffectParam::Radius) == 4.0);

    s.ok("effects.update", with({{"index", 0}, {"enabled", false}}));
    CHECK_FALSE(s.clip(clip)->effects.at(0).enabled);
    CHECK(s.clip(clip)->effects.at(0).value(model::EffectParam::Radius) == 4.0);

    SECTION("a value the effect does not take") {
        CHECK(s.fails("effects.add", with({{"kind", "blur"}, {"values", {{"curvature", 1}}}})) ==
              "invalid-params");
    }
    SECTION("a value out of its range") {
        CHECK(s.fails("effects.update", with({{"index", 0}, {"values", {{"radius", 100000}}}})) ==
              "invalid-params");
    }
    SECTION("an index past the end") {
        CHECK(s.fails("effects.remove", with({{"index", 5}})) == "not-found");
    }
    SECTION("removing one moves the rest up") {
        s.ok("effects.remove", with({{"index", 0}}));
        REQUIRE(s.clip(clip)->effects.size() == 1);
        CHECK(s.clip(clip)->effects.at(0).kind == model::EffectKind::Sharpen);
    }
}

TEST_CASE("A keyframe is placed at a time on the timeline and kept in source time",
          "[script][keyframes]") {
    // The clip sits at 100 and reads its source from 500, so a keyframe asked
    // for at 110 on the timeline belongs at 510 in the source.
    Scripted s;
    const std::string clip = s.place(100, 50);
    const Json target{{"sequence", s.sequence()}, {"clip", clip}};
    Json params = target;
    params.update({{"param", "opacity"}, {"at", at(110)}, {"value", 0.25}});
    s.ok("keyframes.set", params);

    const model::Curve* curve = s.clip(clip)->animation.find(model::Param::Opacity);
    REQUIRE(curve != nullptr);
    REQUIRE(curve->size() == 1);
    CHECK(curve->keyframes().front().time == s.f.at(510));

    const Json described = s.ok("clips.describe", target);
    REQUIRE(described.at("keyframes").size() == 1);
    const Json& key = described.at("keyframes").at(0).at("keys").at(0);
    CHECK(described.at("keyframes").at(0).at("param") == "opacity");
    CHECK(key.at("at") == at(110));
    CHECK(key.at("value") == 0.25);
    CHECK(key.at("interpolation") == "linear");

    SECTION("outside the clip, where nothing would read it") {
        Json outside = params;
        outside["at"] = at(160);
        CHECK(s.fails("keyframes.set", outside) == "invalid-params");
    }
    SECTION("removed again") {
        Json removing = target;
        removing.update({{"param", "opacity"}, {"at", at(110)}});
        s.ok("keyframes.remove", removing);
        const model::Curve* after = s.clip(clip)->animation.find(model::Param::Opacity);
        CHECK((after == nullptr || after->empty()));
    }
}

TEST_CASE("Every parameter keyframes.set declares can be keyed, and reads back by its name",
          "[script][keyframes]") {
    // The declared list and the table behind it are kept by hand. A name in
    // one and not the other, or two names on one parameter, shows up here.
    Scripted s;
    const std::string clip = s.place(0, 50);
    const Json target{{"sequence", s.sequence()}, {"clip", clip}};
    std::int64_t frame = 0;
    for (const std::string& param : optionsOf("keyframes.set", "param")) {
        Json params = target;
        params.update({{"param", param}, {"at", at(++frame)}, {"value", 0.5}});
        INFO(param);
        s.ok("keyframes.set", params);
    }
    // Held, not iterated in place: a range-for over part of a returned value
    // outlives the value it is part of.
    const Json described = s.ok("clips.describe", target);
    std::vector<std::string> named;
    for (const Json& each : described.at("keyframes")) {
        named.push_back(each.at("param").get<std::string>());
        // One key each. Two names on one parameter would show here as two
        // keys under each name, since each name reads the same curve.
        INFO(each.at("param").get<std::string>());
        CHECK(each.at("keys").size() == 1);
    }
    std::vector<std::string> declared = optionsOf("keyframes.set", "param");
    std::sort(named.begin(), named.end());
    std::sort(declared.begin(), declared.end());
    CHECK(named == declared);
}

TEST_CASE("A track's sound, lock and name", "[script][tracks]") {
    Scripted s;
    const Json target{{"sequence", s.sequence()}, {"track", s.track(s.f.a1)}};
    const auto with = [&](Json extra) {
        Json params = target;
        params.update(extra);
        return params;
    };

    s.ok("tracks.setAudio", with({{"gainDb", -3}}));
    s.ok("tracks.setAudio", with({{"muted", true}}));
    CHECK(s.f.track(s.f.a1).isMuted());
    CHECK(s.f.track(s.f.a1).gainDb() == -3.0);  // kept

    s.ok("tracks.rename", with({{"name", "Dialogue"}}));
    CHECK(s.f.track(s.f.a1).name() == "Dialogue");

    s.ok("tracks.setLocked", with({{"locked", true}}));
    CHECK(s.f.track(s.f.a1).isLocked());

    const Json described = s.ok("project.describe");
    bool found = false;
    for (const Json& track : described.at("sequences").at(0).at("tracks")) {
        if (track.at("id") == s.track(s.f.a1)) {
            found = true;
            CHECK(track.at("muted") == true);
            CHECK(track.at("gainDb") == -3.0);
            CHECK(track.at("locked") == true);
        }
    }
    CHECK(found);
}

TEST_CASE("A transition's kind and range", "[script][transitions]") {
    Scripted s;
    s.place(0, 50);
    s.place(50, 50);
    const std::string dissolve = s.ok("transitions.addDissolve", {{"sequence", s.sequence()},
                                                                  {"track", s.track(s.f.v1)},
                                                                  {"at", at(50)},
                                                                  {"duration", at(10)}})
                                     .at("transition")
                                     .get<std::string>();
    const Json target{{"sequence", s.sequence()}, {"transition", dissolve}};
    const auto with = [&](Json extra) {
        Json params = target;
        params.update(extra);
        return params;
    };

    s.ok("transitions.setKind", with({{"kind", "wipe"}, {"direction", "left"}}));
    s.ok("transitions.setKind", with({{"kind", "push"}}));
    const model::Transition& changed = s.f.track(s.f.v1).transitions().front();
    CHECK(changed.kind == model::TransitionKind::Push);
    CHECK(changed.direction == model::TransitionDirection::Left);  // kept

    s.ok("transitions.setRange", with({{"start", at(46)}, {"duration", at(8)}}));
    CHECK(s.f.track(s.f.v1).transitions().front().range == s.f.range(46, 8));

    const Json described = s.ok("project.describe");
    const Json& transition =
        described.at("sequences").at(0).at("tracks").at(0).at("transitions").at(0);
    CHECK(transition.at("kind") == "push");
    CHECK(transition.at("direction") == "left");
}
