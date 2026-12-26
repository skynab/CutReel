#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/script/Session.h"
#include "zaro/ui/Actions.h"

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

// --- Rendering --------------------------------------------------------------

namespace {

/// A renderer that writes the file it is given a line at a time, says so a
/// frame at a time, and remembers what it was asked. `hold` keeps a render
/// waiting after its first frame, for a test that has to do something while
/// one is running.
struct FakeRenderer {
    struct Shared {
        std::mutex mutex;
        std::vector<script::RenderSpec> asked;
        /// How many clips the project it was handed had, read after the hold.
        std::vector<std::size_t> clipsSeen;
        std::atomic<bool> hold{false};
        std::atomic<bool> started{false};
        std::optional<Error> failWith;
        std::optional<Error> notReady;
        std::atomic<int> prepared{0};
        std::atomic<int> wakes{0};
    };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();

    [[nodiscard]] script::Renderer renderer() const {
        script::Renderer out;
        out.prepare = [shared = shared]() -> Status {
            ++shared->prepared;
            if (shared->notReady) {
                return *shared->notReady;
            }
            return {};
        };
        out.render = [shared = shared](
                         const model::Project& project, const script::RenderSpec& spec,
                         const std::function<void(const script::RenderUpdate&)>& onUpdate,
                         const std::function<bool()>& keepGoing,
                         script::RenderReport& report) -> Status {
            {
                const std::lock_guard lock{shared->mutex};
                shared->asked.push_back(spec);
            }
            shared->started = true;
            std::ofstream file{spec.path, std::ios::binary};
            file << "partial";
            for (std::int64_t frame = 1; frame <= spec.frameCount; ++frame) {
                if (!keepGoing()) {
                    return Error{ErrorCode::Cancelled, "stopped"};
                }
                onUpdate(script::RenderUpdate{frame, spec.frameCount, 0.0});
                while (frame == 1 && shared->hold && keepGoing()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
            }
            {
                const model::Sequence* sequence = project.findSequence(spec.sequence);
                std::size_t clips = 0;
                for (const model::Track& track : sequence->videoTracks()) {
                    clips += track.clips().size();
                }
                const std::lock_guard lock{shared->mutex};
                shared->clipsSeen.push_back(clips);
            }
            if (shared->failWith) {
                return *shared->failWith;
            }
            file << "done";
            report.framesEncoded = spec.frameCount;
            report.copyReason = "made up";
            return {};
        };
        return out;
    }

    void install(script::Session& session) const {
        session.setRenderer(renderer(), [shared = shared] { ++shared->wakes; });
    }
};

/// A folder of its own for one test's renders, gone afterwards.
struct Scratch {
    std::filesystem::path root;
    Scratch() {
        static int counter = 0;
        root = std::filesystem::temp_directory_path() /
               ("zaro-script-render-" + std::to_string(++counter));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
    }
    ~Scratch() {
        std::error_code code;
        std::filesystem::remove_all(root, code);
    }
    [[nodiscard]] std::string path(const std::string& name) const {
        return (root / name).generic_string();
    }
    [[nodiscard]] std::vector<std::string> files() const {
        std::vector<std::string> out;
        for (const auto& each : std::filesystem::directory_iterator{root}) {
            out.push_back(each.path().filename().string());
        }
        std::sort(out.begin(), out.end());
        return out;
    }
};

std::string contents(const std::string& path) {
    std::ifstream in{path, std::ios::binary};
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

/// Wait for every render to end, then what they said.
std::vector<Json> settle(script::Session& session) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
    while (session.rendering()) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    std::vector<Json> out;
    for (const std::string& line : session.takeNotifications()) {
        out.push_back(Json::parse(line));
    }
    return out;
}

void waitUntil(const std::atomic<bool>& flag) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
    while (!flag) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
}

/// The notification the contract declares under `name`.
Json declaredNotification(const std::string& name) {
    const Json contract = Json::parse(script::contract());
    for (const Json& each : contract.at("notifications")) {
        if (each.at("name") == name) {
            return each;
        }
    }
    FAIL("the contract declares no notification called " << name);
    return {};
}

/// Whether a notification says what the contract says it does: a JSON-RPC
/// notification, every parameter declared, every required one there.
void checkAgainstContract(const Json& said) {
    INFO(said.dump());
    CHECK(said.at("jsonrpc") == "2.0");
    CHECK_FALSE(said.contains("id"));
    const Json declared = declaredNotification(said.at("method").get<std::string>());
    std::set<std::string> names;
    for (const Json& param : declared.at("params")) {
        const std::string name = param.at("name").get<std::string>();
        names.insert(name);
        if (param.at("required").get<bool>()) {
            CHECK(said.at("params").contains(name));
            CHECK_FALSE(said.at("params").value(name, Json()).is_null());
        }
    }
    for (const auto& [key, value] : said.at("params").items()) {
        INFO(key);
        CHECK(names.count(key) == 1);
    }
}

}  // namespace

TEST_CASE("A render is a job that renders a copy, and says how it went", "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 30);
    fake.shared->hold = true;

    const std::string target = scratch.path("cut.mov");
    const Json started = s.ok("render.start", {{"sequence", s.sequence()}, {"path", target}});
    CHECK(started.at("job") == "job-1");
    CHECK(started.at("frames") == 30);
    CHECK(fake.shared->prepared == 1);

    // Editing goes on while it renders, and does not reach the render: it is
    // of the project as it was asked for.
    waitUntil(fake.shared->started);
    CHECK(s.session.rendering());
    CHECK(s.ok("render.status", {{"job", "job-1"}}).at("state") == "rendering");
    const std::string clip = s.ok("project.describe")
                                 .at("sequences")
                                 .at(0)
                                 .at("tracks")
                                 .at(0)
                                 .at("clips")
                                 .at(0)
                                 .at("id")
                                 .get<std::string>();
    s.ok("clips.remove", {{"sequence", s.sequence()}, {"clips", Json::array({clip})}});
    fake.shared->hold = false;

    const std::vector<Json> said = settle(s.session);
    REQUIRE(said.size() >= 2);
    CHECK(said.front().at("method") == "render.progress");
    CHECK(said.front().at("params").at("job") == "job-1");
    const Json& finished = said.back();
    CHECK(finished.at("method") == "render.finished");
    CHECK(finished.at("params").at("state") == "done");
    CHECK(finished.at("params").at("path") == target);
    CHECK(finished.at("params").at("error").is_null());
    CHECK(finished.at("params").at("framesEncoded") == 30);
    for (const Json& each : said) {
        checkAgainstContract(each);
    }
    CHECK(fake.shared->wakes >= 2);
    CHECK(s.session.takeNotifications().empty());

    // Written beside the target under another name, with the same extension,
    // and moved over it at the end: only the finished file is left.
    REQUIRE(fake.shared->asked.size() == 1);
    const script::RenderSpec& spec = fake.shared->asked.front();
    CHECK(spec.path != target);
    CHECK(std::filesystem::path{spec.path}.extension() == ".mov");
    CHECK(spec.startFrame == 0);
    CHECK(spec.frameCount == 30);
    CHECK(spec.sequence == s.f.sequenceId);
    CHECK(fake.shared->clipsSeen == std::vector<std::size_t>{1});
    CHECK(contents(target) == "partialdone");
    CHECK(scratch.files() == std::vector<std::string>{"cut.mov"});

    const Json status = s.ok("render.status", {{"job", "job-1"}});
    CHECK(status.at("state") == "done");
    CHECK(status.at("framesDone") == 30);
    CHECK_FALSE(s.session.anyFailed());
}

TEST_CASE("A render's range is the sequence's own frames, exactly", "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;

    // Nothing on the timeline is nothing to render.
    CHECK(s.fails("render.start", {{"sequence", s.sequence()}, {"path", scratch.path("a.mov")}}) ==
          "invalid-state");

    s.place(0, 100);
    const auto start = [&](const Json& range) {
        Json params{{"sequence", s.sequence()}, {"path", scratch.path("a.mov")}, {"replace", true}};
        params.update(range);
        return s.call("render.start", params);
    };
    // Two seconds at 24 is fifty frames at 25.
    const Json converted = start({{"start", at(24, "24")}, {"end", at(48, "24")}});
    REQUIRE(converted.contains("result"));
    CHECK(converted.at("result").at("frames") == 25);
    // Twenty-five frames in no time at all are not twenty-five lines: a
    // render says how it is going at most ten times a second.
    const std::vector<Json> said = settle(s.session);
    const auto progress = std::count_if(said.begin(), said.end(), [](const Json& each) {
        return each.at("method") == "render.progress";
    });
    CHECK(progress >= 1);
    CHECK(progress <= 2);
    REQUIRE(fake.shared->asked.size() == 1);
    CHECK(fake.shared->asked.front().startFrame == 25);
    CHECK(fake.shared->asked.front().frameCount == 25);

    // One frame at 24 falls between two at 25.
    CHECK(start({{"end", at(1, "24")}}).at("error").at("data").at("code") == "invalid-params");
    CHECK(start({{"start", at(-1)}}).at("error").at("data").at("code") == "invalid-params");
    CHECK(start({{"end", at(101)}}).at("error").at("data").at("code") == "invalid-params");
    CHECK(start({{"start", at(50)}, {"end", at(50)}}).at("error").at("data").at("code") ==
          "invalid-params");
    CHECK(start({{"width", -2}}).at("error").at("data").at("code") == "invalid-params");
    CHECK(start({{"path", ""}}).at("error").at("data").at("code") == "invalid-params");
    CHECK(fake.shared->asked.size() == 1);
}

TEST_CASE("A render writes over a file only when told to, and a failed one leaves it be",
          "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);
    const std::string target = scratch.path("cut.mp4");
    std::ofstream{target, std::ios::binary} << "old";

    fake.shared->failWith = Error{ErrorCode::Unsupported, "no such encoder"};
    s.ok("render.start", {{"sequence", s.sequence()}, {"path", target}, {"replace", true}});
    const std::vector<Json> failed = settle(s.session);
    REQUIRE_FALSE(failed.empty());
    const Json& end = failed.back().at("params");
    CHECK(end.at("state") == "failed");
    CHECK(end.at("error").at("code") == "unsupported");
    CHECK(end.at("error").at("message") == "no such encoder");
    checkAgainstContract(failed.back());
    CHECK(contents(target) == "old");
    CHECK(scratch.files() == std::vector<std::string>{"cut.mp4"});
    CHECK(s.ok("render.status", {{"job", "job-1"}}).at("error").at("code") == "unsupported");
    // A failed render is a failed script, as a failed request is: nothing
    // else here has failed yet.
    CHECK(s.session.anyFailed());

    CHECK(s.fails("render.start", {{"sequence", s.sequence()}, {"path", target}}) ==
          "already-exists");
    CHECK_FALSE(s.session.rendering());

    fake.shared->failWith.reset();
    s.ok("render.start", {{"sequence", s.sequence()}, {"path", target}, {"replace", true}});
    CHECK(settle(s.session).back().at("params").at("state") == "done");
    CHECK(contents(target) == "partialdone");
    CHECK(scratch.files() == std::vector<std::string>{"cut.mp4"});
}

TEST_CASE("A script cannot render a picture sequence", "[script][render]") {
    // A frame per file: a job that writes beside its target and moves it over
    // at the end has no way to move a thousand files at once, so a render
    // stopped halfway would leave half a sequence that looks delivered.
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);
    CHECK(s.fails("render.start", {{"sequence", s.sequence()},
                                   {"path", scratch.path("shot_%06d.png")}}) == "unsupported");
    CHECK_FALSE(s.session.rendering());
    CHECK(fake.shared->asked.empty());
    CHECK(scratch.files().empty());
}

TEST_CASE("A script can render a stem, and keep the transparency", "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);

    s.ok("render.start",
         {{"sequence", s.sequence()}, {"path", scratch.path("music.wav")}, {"role", "music"}});
    s.ok("render.start",
         {{"sequence", s.sequence()}, {"path", scratch.path("logo.mov")}, {"alpha", true}});
    s.ok("render.start", {{"sequence", s.sequence()}, {"path", scratch.path("plain.mov")}});
    settle(s.session);

    // What the renderer was handed, which is where the file's contents are
    // decided: one role's sound, the transparency, and for neither, the
    // whole mix over black as before.
    REQUIRE(fake.shared->asked.size() == 3);
    CHECK(fake.shared->asked[0].role == model::AudioRole::Music);
    CHECK_FALSE(fake.shared->asked[0].alpha);
    CHECK_FALSE(fake.shared->asked[1].role.has_value());
    CHECK(fake.shared->asked[1].alpha);
    CHECK_FALSE(fake.shared->asked[2].role.has_value());
    CHECK_FALSE(fake.shared->asked[2].alpha);
}

TEST_CASE("A stem needs a role the program knows, and the sound to take it from",
          "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);

    // Refused by name, with the roles there are, rather than rendered as the
    // whole mix under a stem's name.
    CHECK(s.fails("render.start", {{"sequence", s.sequence()},
                                   {"path", scratch.path("speech.wav")},
                                   {"role", "speech"}}) == "invalid-params");
    CHECK(s.fails("render.start", {{"sequence", s.sequence()},
                                   {"path", scratch.path("quiet.mov")},
                                   {"role", "dialogue"},
                                   {"audio", false}}) == "invalid-params");
    CHECK_FALSE(s.session.rendering());
    CHECK(fake.shared->asked.empty());
    CHECK(scratch.files().empty());
}

TEST_CASE("A script can ask for a bit depth", "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);

    s.ok("render.start",
         {{"sequence", s.sequence()}, {"path", scratch.path("deep.mov")}, {"bitDepth", 16}});
    s.ok("render.start",
         {{"sequence", s.sequence()}, {"path", scratch.path("high10.mp4")}, {"bitDepth", 10}});
    s.ok("render.start", {{"sequence", s.sequence()}, {"path", scratch.path("own.mov")}});
    settle(s.session);

    // Handed on as asked, and zero -- the file's own -- when not asked. The
    // renderer is where a codec that cannot hold it is refused.
    REQUIRE(fake.shared->asked.size() == 3);
    CHECK(fake.shared->asked[0].bitDepth == 16);
    CHECK(fake.shared->asked[1].bitDepth == 10);
    CHECK(fake.shared->asked[2].bitDepth == 0);
}

TEST_CASE("A depth no picture is written at is refused before anything is queued",
          "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);

    for (const int depth : {9, 24, 1, -8}) {
        INFO("bitDepth " << depth);
        CHECK(s.fails("render.start", {{"sequence", s.sequence()},
                                       {"path", scratch.path("odd.mov")},
                                       {"bitDepth", depth}}) == "invalid-params");
    }
    CHECK_FALSE(s.session.rendering());
    CHECK(fake.shared->asked.empty());
    CHECK(scratch.files().empty());
}

TEST_CASE("api.methods says when a parameter arrived after its method", "[script][contract]") {
    // render.start is 1.2, role and alpha are 1.4, and bitDepth is 1.5. A
    // script that sends one to an older editor is refused for an unknown
    // parameter, so it has to be able to tell. A parameter that came with its
    // method says nothing.
    Scripted s;
    const Json methods = s.ok("api.methods").at("methods");
    const auto render = std::find_if(methods.begin(), methods.end(), [](const Json& method) {
        return method.at("name") == "render.start";
    });
    REQUIRE(render != methods.end());
    CHECK(render->at("since") == "1.2");
    std::map<std::string, std::string> since;
    for (const Json& param : render->at("params")) {
        since[param.at("name").get<std::string>()] =
            param.contains("since") ? param.at("since").get<std::string>() : std::string{};
    }
    CHECK(since.at("role") == "1.4");
    CHECK(since.at("alpha") == "1.4");
    CHECK(since.at("bitDepth") == "1.5");
    CHECK(since.at("path").empty());
    CHECK(since.at("replace").empty());
}

TEST_CASE("A render can be called off, queued or running, and leaves nothing", "[script][render]") {
    Scripted s;
    FakeRenderer fake;
    fake.install(s.session);
    Scratch scratch;
    s.place(0, 10);
    fake.shared->hold = true;

    s.ok("render.start", {{"sequence", s.sequence()}, {"path", scratch.path("a.mov")}});
    s.ok("render.start", {{"sequence", s.sequence()}, {"path", scratch.path("b.mov")}});
    waitUntil(fake.shared->started);
    // One at a time, in the order asked.
    CHECK(s.ok("render.status", {{"job", "job-2"}}).at("state") == "queued");

    s.ok("render.cancel", {{"job", "job-2"}});
    s.ok("render.cancel", {{"job", "job-1"}});
    const std::vector<Json> said = settle(s.session);

    std::vector<std::pair<std::string, std::string>> ends;
    for (const Json& each : said) {
        if (each.at("method") == "render.finished") {
            ends.emplace_back(each.at("params").at("job").get<std::string>(),
                              each.at("params").at("state").get<std::string>());
        }
    }
    CHECK(ends == std::vector<std::pair<std::string, std::string>>{{"job-2", "cancelled"},
                                                                   {"job-1", "cancelled"}});
    CHECK(fake.shared->asked.size() == 1);
    CHECK(scratch.files().empty());
    // Called off is not failed.
    CHECK_FALSE(s.session.anyFailed());

    CHECK(s.fails("render.cancel", {{"job", "job-1"}}) == "invalid-state");
    CHECK(s.fails("render.status", {{"job", "job-9"}}) == "not-found");
    CHECK(s.fails("render.status", {{"job", "clip-1"}}) == "invalid-params");
}

TEST_CASE("A session that goes away stops its render and leaves nothing", "[script][render]") {
    Scratch scratch;
    FakeRenderer fake;
    fake.shared->hold = true;
    {
        Scripted s;
        fake.install(s.session);
        s.place(0, 10);
        s.ok("render.start", {{"sequence", s.sequence()}, {"path", scratch.path("a.mov")}});
        waitUntil(fake.shared->started);
    }
    CHECK(scratch.files().empty());
}

TEST_CASE("A session renders only with a renderer, and only once it is ready", "[script][render]") {
    Scratch scratch;
    {
        Scripted s;
        s.place(0, 10);
        CHECK(s.fails("render.start", {{"sequence", s.sequence()},
                                       {"path", scratch.path("a.mov")}}) == "unsupported");
        CHECK(s.fails("render.status", {{"job", "job-1"}}) == "not-found");
        CHECK(s.session.takeNotifications().empty());
    }
    {
        Scripted s;
        FakeRenderer fake;
        fake.shared->notReady = Error{ErrorCode::Io, "no font engine"};
        fake.install(s.session);
        s.place(0, 10);
        CHECK(s.fails("render.start",
                      {{"sequence", s.sequence()}, {"path", scratch.path("a.mov")}}) == "io");
        CHECK_FALSE(s.session.rendering());
        CHECK(fake.shared->asked.empty());
    }
}

// --- Actions ----------------------------------------------------------------

TEST_CASE("actions.list is the catalogue's actions a script may run", "[script][actions]") {
    std::vector<std::string> scriptable;
    for (const ui::ActionInfo& action : ui::allActions()) {
        if (action.scriptable) {
            scriptable.emplace_back(action.id);
        }
    }
    REQUIRE_FALSE(scriptable.empty());

    Scripted s;
    const Json listed = s.ok("actions.list");
    std::vector<std::string> ids;
    for (const Json& each : listed.at("actions")) {
        ids.push_back(each.at("id").get<std::string>());
        CHECK_FALSE(each.at("label").get<std::string>().empty());
    }
    CHECK(ids == scriptable);
    CHECK(Json::parse(script::contract()).at("actions") == Json(scriptable));
    // Headless, there is nothing to run them in.
    CHECK(listed.at("runnable") == false);

    script::Editor editor;
    editor.run = [](std::string_view) -> Result<std::vector<script::ActionMessage>> {
        return std::vector<script::ActionMessage>{};
    };
    s.session.setEditor(std::move(editor));
    CHECK(s.ok("actions.list").at("runnable") == true);
}

TEST_CASE("actions.run runs what a script may, and hands back what it said", "[script][actions]") {
    Scripted s;
    CHECK(s.fails("actions.run", {{"action", "razor"}}) == "unsupported");

    std::vector<std::string> ran;
    script::Editor editor;
    editor.run = [&](std::string_view id) -> Result<std::vector<script::ActionMessage>> {
        ran.emplace_back(id);
        if (id == "add-marker") {
            // An action edits the way the window does: on the same history.
            auto added = edit::makeAddMarker(s.f.project, s.f.sequenceId,
                                             time::RationalTime{10, time::rates::fps25},
                                             time::RationalTime{0, time::rates::fps25}, "Here");
            if (!added) {
                return added.error();
            }
            s.f.stack.execute(s.f.project, std::move(*added));
            return std::vector<script::ActionMessage>{};
        }
        if (id == "zoom-in") {
            return Error{ErrorCode::Unsupported, "zoom-in does nothing in this window"};
        }
        return std::vector<script::ActionMessage>{
            {"Copy", "Select a clip on the timeline first.", false}};
    };
    s.session.setEditor(std::move(editor));

    const Json copied = s.ok("actions.run", {{"action", "copy-clips"}});
    REQUIRE(copied.at("messages").size() == 1);
    CHECK(copied.at("messages").at(0) == Json{{"title", "Copy"},
                                              {"text", "Select a clip on the timeline first."},
                                              {"warning", false}});

    // Never handed to the host: not ones a script may run, or not actions at all.
    CHECK(s.fails("actions.run", {{"action", "undo"}}) == "unsupported");
    CHECK(s.fails("actions.run", {{"action", "export-sequence"}}) == "unsupported");
    CHECK(s.fails("actions.run", {{"action", "no-such-thing"}}) == "not-found");
    CHECK(s.fails("actions.run", {{"action", "zoom-in"}}) == "unsupported");
    CHECK(ran == std::vector<std::string>{"copy-clips", "zoom-in"});

    // Inside a transaction an action's edit is part of the script's step, and
    // goes when it is aborted.
    s.ok("transaction.begin");
    s.ok("actions.run", {{"action", "add-marker"}});
    CHECK(s.f.sequence().markers().size() == 1);
    s.ok("transaction.abort");
    CHECK(s.f.sequence().markers().empty());
}

// --- The editor's playhead and selection --------------------------------------

namespace {

/// An editor that keeps a playhead and a selection and does nothing else.
struct FakeEditor {
    struct State {
        model::SequenceId sequence;
        time::RationalTime playhead;
        std::vector<edit::ClipRef> selection;
        int moves{0};
        int selects{0};
    };
    std::shared_ptr<State> state = std::make_shared<State>();

    void install(script::Session& session, model::SequenceId sequence) const {
        state->sequence = sequence;
        // A time made with no rate, as an editor's playhead starts: at 24,
        // whatever the sequence's.
        state->playhead = time::RationalTime{};
        script::Editor editor;
        editor.view = [state = state] {
            return script::EditorView{state->sequence, state->playhead, state->selection};
        };
        editor.setPlayhead = [state = state](const time::RationalTime& at) {
            state->playhead = at;
            ++state->moves;
        };
        editor.select = [state = state](const std::vector<edit::ClipRef>& clips) {
            state->selection = clips;
            ++state->selects;
        };
        session.setEditor(std::move(editor));
    }
};

}  // namespace

TEST_CASE("Only the editor has a playhead and a selection", "[script][editor]") {
    Scripted s;
    CHECK(s.fails("editor.describe") == "unsupported");
    CHECK(s.fails("editor.setPlayhead", {{"at", at(0)}}) == "unsupported");
    CHECK(s.fails("editor.select") == "unsupported");
}

TEST_CASE("A script puts the editor's playhead on a frame, exactly", "[script][editor]") {
    Scripted s;
    FakeEditor fake;
    fake.install(s.session, s.f.sequenceId);
    s.place(0, 100);

    // The playhead is said in the sequence's frames, whatever rate the editor
    // keeps it in.
    const Json described = s.ok("editor.describe");
    CHECK(described.at("sequence") == s.sequence());
    CHECK(described.at("playhead") == at(0));
    fake.state->playhead = time::RationalTime{48, time::rates::fps24};
    CHECK(s.ok("editor.describe").at("playhead") == at(50));
    CHECK(described.at("selection") == Json::array());

    // Two seconds at 24 is frame fifty at 25, and the reply says where it is.
    const Json moved = s.ok("editor.setPlayhead", {{"at", at(48, "24")}});
    CHECK(moved.at("playhead") == at(50));
    CHECK(fake.state->playhead == time::RationalTime{50, time::rates::fps25});

    // The last frame is the last with a picture; anywhere else is refused
    // rather than moved, as is a time between frames.
    CHECK(s.ok("editor.setPlayhead", {{"at", at(99)}}).at("playhead") == at(99));
    CHECK(s.fails("editor.setPlayhead", {{"at", at(100)}}) == "invalid-params");
    CHECK(s.fails("editor.setPlayhead", {{"at", at(-1)}}) == "invalid-params");
    CHECK(s.fails("editor.setPlayhead", {{"at", at(1, "24")}}) == "invalid-params");
    CHECK(fake.state->moves == 2);
    CHECK(fake.state->playhead == time::RationalTime{99, time::rates::fps25});
}

TEST_CASE("A script selects exactly the clips it names", "[script][editor]") {
    Scripted s;
    FakeEditor fake;
    fake.install(s.session, s.f.sequenceId);
    const std::string first = s.place(0, 25);
    const std::string second = s.place(50, 25, s.f.v2);

    const Json picked = s.ok("editor.select", {{"clips", Json::array({second, first, second})}});
    CHECK(picked.at("selection") == Json::array({second, first}));
    REQUIRE(fake.state->selection.size() == 2);
    // Handed over with the tracks they are on, the one named first first.
    CHECK(fake.state->selection.at(0).track == s.f.v2);
    CHECK(fake.state->selection.at(1).track == s.f.v1);

    // A clip that is not in the editor's sequence selects nothing at all.
    CHECK(s.fails("editor.select", {{"clips", Json::array({first, "clip-999"})}}) == "not-found");
    CHECK(fake.state->selects == 1);
    CHECK(s.fails("editor.select", {{"clips", Json::array()}}) == "invalid-params");

    CHECK(s.ok("editor.select").at("selection") == Json::array());
    CHECK(fake.state->selection.empty());
}
