// Every method of the first catalogue, and the table that lists them.
//
// A handler reads its checked parameters, builds a command from the edit
// operations and executes it on the session's undo history -- the same path
// a hand edit takes. What it answers is built here too, from the model, in the
// shapes the contract promises: never the model's own types, never the
// project file's.
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/io/ProjectIo.h"
#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/model/Sequence.h"
#include "zaro/core/time/TimeRange.h"

#include "Catalogue.h"

namespace zaro::script::detail {
namespace {

using model::Sequence;
using model::Track;
using model::TrackKind;
using time::RationalTime;
using time::TimeRange;

// --- Finding things ---------------------------------------------------------

template <typename F>
void forEachTrack(const Sequence& sequence, F&& visit) {
    for (const Track& track : sequence.videoTracks()) {
        visit(track);
    }
    for (const Track& track : sequence.audioTracks()) {
        visit(track);
    }
}

Sequence& sequenceIn(Context& context, model::SequenceId id) {
    Sequence* sequence = context.project.findSequence(id);
    if (sequence == nullptr) {
        notFound("there is no " + encodeId(Kind::Sequence, id.value()) + " in the project");
    }
    return *sequence;
}

Sequence& sequenceOf(Context& context, const Params& params) {
    return sequenceIn(context, params.sequence("sequence"));
}

const Track& trackIn(const Sequence& sequence, model::TrackId id) {
    const Track* track = sequence.findTrack(id);
    if (track == nullptr) {
        notFound("there is no " + encodeId(Kind::Track, id.value()) + " in " +
                 encodeId(Kind::Sequence, sequence.id().value()));
    }
    return *track;
}

edit::ClipRef clipIn(const Sequence& sequence, model::ClipId id) {
    std::optional<edit::ClipRef> found;
    forEachTrack(sequence, [&](const Track& track) {
        if (!found && track.find(id) != nullptr) {
            found = edit::ClipRef{track.id(), id};
        }
    });
    if (!found) {
        notFound("there is no " + encodeId(Kind::Clip, id.value()) + " in " +
                 encodeId(Kind::Sequence, sequence.id().value()));
    }
    return *found;
}

const model::Marker& markerIn(const Sequence& sequence, model::MarkerId id) {
    for (const model::Marker& marker : sequence.markers()) {
        if (marker.id == id) {
            return marker;
        }
    }
    notFound("there is no " + encodeId(Kind::Marker, id.value()) + " in " +
             encodeId(Kind::Sequence, sequence.id().value()));
}

model::TrackId trackOfTransition(const Sequence& sequence, model::TransitionId id) {
    model::TrackId found;
    forEachTrack(sequence, [&](const Track& track) {
        if (!found.isValid() && track.findTransition(id) != nullptr) {
            found = track.id();
        }
    });
    if (!found.isValid()) {
        notFound("there is no " + encodeId(Kind::Transition, id.value()) + " in " +
                 encodeId(Kind::Sequence, sequence.id().value()));
    }
    return found;
}

/// A time parameter on the sequence's own frames.
RationalTime timelineTime(const Sequence& sequence, const Params& params, std::string_view name) {
    return exactlyAt(params.time(name), sequence.frameRate(), "\"" + std::string{name} + "\"");
}

std::int32_t int32Param(const Params& params, std::string_view name, std::int64_t fallback,
                        std::int64_t least) {
    const std::int64_t value = params.integer(name, fallback);
    if (value < least || value > std::numeric_limits<std::int32_t>::max()) {
        invalidParams("\"" + std::string{name} + "\" is out of range");
    }
    return static_cast<std::int32_t>(value);
}

[[noreturn]] void refusedAs(std::string code, std::string message) {
    throw Failure{kRefused, std::move(code), std::move(message)};
}

// --- Doing things -----------------------------------------------------------

/// Execute a built edit, or answer with why it was refused.
///
/// Outside a transaction every call is its own undo step, even when the last
/// one changed the same thing: merging is for a drag, where three hundred
/// moves are one gesture, and two calls in a script are two decisions.
void run(Context& context, Result<edit::CommandPtr> built) {
    if (!built) {
        refused(built.error());
    }
    if (!context.transactionStart) {
        context.commands.breakMerge();
    }
    context.commands.execute(context.project, std::move(*built));
}

// --- Describing things ------------------------------------------------------

Json describeMedia(const model::MediaRef& media) {
    const media::VideoStreamInfo* video = media.info.primaryVideo();
    const media::AudioStreamInfo* audio = media.info.primaryAudio();
    const bool still = media.info.isStill();
    Json rate = nullptr;
    Json duration = nullptr;
    // In the file's own units, so it is exact: frames for picture, samples for
    // sound alone. A still has no length of its own.
    if (video != nullptr && !still) {
        rate = encodeRate(video->frameRate);
        duration = encodeTime(RationalTime::fromSeconds(media.info.duration, video->frameRate));
    } else if (video == nullptr && audio != nullptr) {
        duration = encodeTime(RationalTime::fromSeconds(media.info.duration, audio->sampleRate));
    }
    return Json{{"id", encode(Kind::Media, media.id)},
                {"name", media.name},
                {"path", media.path},
                {"hasPicture", video != nullptr},
                {"hasSound", audio != nullptr},
                {"still", still},
                {"rate", rate},
                {"duration", duration}};
}

Json describeTrack(const Track& track) {
    Json clips = Json::array();
    for (const model::Clip& clip : track.clips()) {
        clips.push_back(Json{{"id", encode(Kind::Clip, clip.id)},
                             {"name", clip.name},
                             {"media", encode(Kind::Media, clip.source)},
                             {"start", encodeTime(clip.start())},
                             {"duration", encodeTime(clip.timelineRange.duration())},
                             {"sourceStart", encodeTime(clip.sourceRange.start())},
                             {"enabled", clip.enabled},
                             {"link", encode(Kind::Link, clip.link)}});
    }
    Json transitions = Json::array();
    for (const model::Transition& transition : track.transitions()) {
        transitions.push_back(Json{{"id", encode(Kind::Transition, transition.id)},
                                   {"start", encodeTime(transition.range.start())},
                                   {"duration", encodeTime(transition.range.duration())}});
    }
    return Json{{"id", encode(Kind::Track, track.id())},
                {"kind", track.kind() == TrackKind::Video ? "video" : "audio"},
                {"name", track.name()},
                {"locked", track.isLocked()},
                {"clips", std::move(clips)},
                {"transitions", std::move(transitions)}};
}

Json describeSequence(const Sequence& sequence) {
    Json tracks = Json::array();
    forEachTrack(sequence, [&](const Track& track) { tracks.push_back(describeTrack(track)); });
    Json markers = Json::array();
    for (const model::Marker& marker : sequence.markers()) {
        markers.push_back(Json{{"id", encode(Kind::Marker, marker.id)},
                               {"start", encodeTime(marker.range.start())},
                               {"duration", encodeTime(marker.range.duration())},
                               {"name", marker.name},
                               {"note", marker.note},
                               {"colour", marker.colour}});
    }
    return Json{{"id", encode(Kind::Sequence, sequence.id())},
                {"name", sequence.name()},
                {"rate", encodeRate(sequence.frameRate())},
                {"width", sequence.width()},
                {"height", sequence.height()},
                {"duration", encodeTime(sequence.duration())},
                {"tracks", std::move(tracks)},
                {"markers", std::move(markers)}};
}

// --- api --------------------------------------------------------------------

Json apiVersion(Context& /*context*/, const Params& /*params*/) {
    return Json{{"major", kApiVersion.major}, {"minor", kApiVersion.minor}};
}

Json apiMethods(Context& /*context*/, const Params& /*params*/) {
    return Json{{"methods", describeMethods()}};
}

// --- project ----------------------------------------------------------------

Json projectOpen(Context& context, const Params& params) {
    if (context.transactionStart) {
        invalidState("a project cannot be opened inside a transaction; commit or abort it first");
    }
    const std::string path = params.string("path");
    auto loaded = io::loadProject(path);
    if (!loaded) {
        refused(loaded.error());
    }
    context.project = std::move(loaded->project);
    // The history was the old project's, and undoing it into this one would
    // restore snapshots of a project that is not open.
    context.commands.clear();
    context.file = ProjectFile{path, loaded->unknown};
    return Json::object();
}

Json projectSave(Context& context, const Params& params) {
    const std::string path = params.string("path", context.file->path);
    if (path.empty()) {
        invalidParams("this project has not been saved anywhere yet; give a \"path\"");
    }
    if (const Status saved = io::saveProject(context.project, path, context.file->unknown);
        !saved) {
        refused(saved.error());
    }
    context.file->path = path;
    context.commands.markSaved();
    return Json{{"path", path}};
}

Json projectDescribe(Context& context, const Params& /*params*/) {
    Json sequences = Json::array();
    for (const Sequence& sequence : context.project.sequences()) {
        sequences.push_back(describeSequence(sequence));
    }
    Json media = Json::array();
    for (const model::MediaRef& each : context.project.media()) {
        media.push_back(describeMedia(each));
    }
    return Json{{"sequences", std::move(sequences)},
                {"media", std::move(media)},
                {"activeSequence", encode(Kind::Sequence, context.project.activeSequence())}};
}

// --- media ------------------------------------------------------------------

Json mediaImport(Context& context, const Params& params) {
    if (!context.prober) {
        refusedAs("unsupported", "this session cannot read media files");
    }
    const std::string path = params.string("path");
    auto probed = context.prober(path);
    if (!probed) {
        refused(probed.error());
    }
    model::MediaRef media;
    media.id = context.project.ids().next<model::MediaRefTag>();
    media.path = path;
    // Either separator: a Windows path arrives with backslashes.
    media.name = params.string("name", path.substr(path.find_last_of("/\\") + 1));
    media.info = std::move(*probed);
    const model::MediaRefId id = media.id;
    run(context, edit::makeImportMedia(context.project, std::move(media)));
    return describeMedia(*context.project.findMedia(id));
}

Json mediaList(Context& context, const Params& /*params*/) {
    Json media = Json::array();
    for (const model::MediaRef& each : context.project.media()) {
        media.push_back(describeMedia(each));
    }
    return Json{{"media", std::move(media)}};
}

// --- sequences and tracks ---------------------------------------------------

Json sequencesCreate(Context& context, const Params& params) {
    Sequence sequence{context.project.ids().next<model::SequenceTag>(), params.string("name"),
                      params.rate("rate")};
    sequence.setSize(int32Param(params, "width", 0, 1), int32Param(params, "height", 0, 1));
    const model::SequenceId id = sequence.id();
    run(context, edit::makeAddSequence(context.project, std::move(sequence)));
    return Json{{"sequence", encode(Kind::Sequence, id)}};
}

Json tracksAdd(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::SequenceId sequenceId = sequence.id();
    const TrackKind kind = params.string("kind") == "video" ? TrackKind::Video : TrackKind::Audio;
    std::set<std::uint64_t> before;
    forEachTrack(sequence, [&](const Track& track) { before.insert(track.id().value()); });

    run(context, edit::makeAddTrack(context.project, sequenceId, kind,
                                    params.string("name", std::string{})));

    model::TrackId added;
    forEachTrack(sequenceIn(context, sequenceId), [&](const Track& track) {
        if (!before.contains(track.id().value())) {
            added = track.id();
        }
    });
    return Json{{"track", encode(Kind::Track, added)}};
}

Json tracksRemove(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const Track& track = trackIn(sequence, params.track("track"));
    run(context, edit::makeRemoveTrack(context.project, sequence.id(), track.id()));
    return Json::object();
}

// --- clips ------------------------------------------------------------------

Json clipsPlace(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::SequenceId sequenceId = sequence.id();
    const Track& track = trackIn(sequence, params.track("track"));
    const model::MediaRefId mediaId = params.media("media");
    const model::MediaRef* media = context.project.findMedia(mediaId);
    if (media == nullptr) {
        notFound("there is no " + encodeId(Kind::Media, mediaId.value()) + " in the project");
    }
    const media::VideoStreamInfo* video = media->info.primaryVideo();
    const bool still = media->info.isStill();
    const std::string mediaName = encodeId(Kind::Media, mediaId.value());
    if (track.kind() == TrackKind::Video && video == nullptr) {
        refusedAs("invalid-data", mediaName + " has no picture to put on a video track");
    }
    if (track.kind() == TrackKind::Audio && media->info.primaryAudio() == nullptr) {
        refusedAs("invalid-data", mediaName + " has no sound to put on an audio track");
    }

    const time::Rational& rate = sequence.frameRate();
    const RationalTime at = timelineTime(sequence, params, "at");
    if (at.frames() < 0) {
        invalidParams("\"at\" is before the start of the sequence");
    }
    // Source positions are counted in the file's own frames where it has
    // them. A still has none, and sound alone has no frames to count.
    const time::Rational sourceRate = (video != nullptr && !still) ? video->frameRate : rate;
    if (still && params.has("sourceIn")) {
        invalidParams("a still has no \"sourceIn\": every moment of it is the same picture");
    }
    const RationalTime sourceIn = params.has("sourceIn")
                                      ? params.time("sourceIn").rescaledTo(sourceRate)
                                      : RationalTime{0, sourceRate};
    if (sourceIn.frames() < 0) {
        invalidParams("\"sourceIn\" is before the start of the media");
    }

    RationalTime duration{0, rate};
    // Reading past the end of the file is the edit's to refuse, and it does.
    if (params.has("duration")) {
        duration = timelineTime(sequence, params, "duration");
    } else if (still) {
        duration =
            RationalTime::fromSeconds(time::Rational::fromInt(media::kDefaultStillSeconds), rate);
    } else {
        duration = RationalTime::fromSeconds(media->info.duration - sourceIn.toSeconds(), rate);
    }
    if (duration.frames() <= 0) {
        invalidParams("the clip would have no frames");
    }

    model::Clip clip;
    clip.id = context.project.ids().next<model::ClipTag>();
    clip.source = mediaId;
    clip.name = params.string("name", media->name);
    clip.timelineRange = TimeRange{at, duration};
    // A still's source range mirrors its timeline range, at the sequence's
    // rate: animation is read in source time, and this is what makes it move.
    clip.sourceRange = still ? TimeRange{RationalTime{0, rate}, duration}
                             : TimeRange{sourceIn, duration.rescaledTo(sourceRate)};
    const model::ClipId id = clip.id;
    const edit::EditTarget target{sequenceId, track.id()};
    run(context, params.string("mode", "overwrite") == "insert"
                     ? edit::makeInsert(context.project, target, std::move(clip))
                     : edit::makeOverwrite(context.project, target, std::move(clip)));
    return Json{{"clip", encode(Kind::Clip, id)}};
}

Json clipsMove(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const edit::ClipRef clip = clipIn(sequence, params.clip("clip"));
    const RationalTime to = timelineTime(sequence, params, "to");
    const model::TrackId toTrack =
        params.has("track") ? trackIn(sequence, params.track("track")).id() : clip.track;
    run(context,
        edit::makeMove(context.project, {sequence.id(), clip.track}, clip.clip, toTrack, to));
    return Json::object();
}

Json clipsTrim(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const edit::ClipRef clip = clipIn(sequence, params.clip("clip"));
    const edit::Edge edge = params.string("edge") == "in" ? edit::Edge::In : edit::Edge::Out;
    const RationalTime delta = timelineTime(sequence, params, "delta");
    const edit::EditTarget target{sequence.id(), clip.track};
    run(context, params.boolean("ripple", false)
                     ? edit::makeRippleTrim(context.project, target, clip.clip, edge, delta)
                     : edit::makeTrim(context.project, target, clip.clip, edge, delta));
    return Json::object();
}

Json clipsRazor(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::SequenceId sequenceId = sequence.id();
    const model::TrackId trackId = trackIn(sequence, params.track("track")).id();
    const RationalTime at = timelineTime(sequence, params, "at");
    run(context, edit::makeRazor(context.project, {sequenceId, trackId}, at));

    // The two halves, so a script can go on to act on either without looking
    // for them.
    const Track& track = trackIn(sequenceIn(context, sequenceId), trackId);
    const model::Clip* left = track.clipAt(at - RationalTime{1, at.rate()});
    const model::Clip* right = track.clipAt(at);
    return Json{
        {"clips",
         Json::array({encode(Kind::Clip, left != nullptr ? left->id : model::ClipId{}),
                      encode(Kind::Clip, right != nullptr ? right->id : model::ClipId{})})}};
}

std::vector<edit::ClipRef> clipRefs(const Sequence& sequence, const Params& params) {
    std::vector<edit::ClipRef> refs;
    for (const model::ClipId id : params.clips("clips")) {
        refs.push_back(clipIn(sequence, id));
    }
    return refs;
}

Json clipsRemove(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    run(context, edit::makeRemoveClips(context.project, sequence.id(), clipRefs(sequence, params),
                                       params.boolean("ripple", false)));
    return Json::object();
}

Json clipsLink(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    run(context, edit::makeLinkClips(context.project, sequence.id(), clipRefs(sequence, params)));
    return Json::object();
}

Json clipsUnlink(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const edit::ClipRef clip = clipIn(sequence, params.clip("clip"));
    run(context, edit::makeUnlinkClips(context.project, {sequence.id(), clip.track}, clip.clip));
    return Json::object();
}

Json clipsSetEnabled(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const edit::ClipRef clip = clipIn(sequence, params.clip("clip"));
    run(context, edit::makeSetClipEnabled(context.project, {sequence.id(), clip.track}, clip.clip,
                                          params.boolean("enabled", true)));
    return Json::object();
}

// --- markers ----------------------------------------------------------------

Json markersAdd(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::SequenceId sequenceId = sequence.id();
    const RationalTime at = timelineTime(sequence, params, "at");
    const RationalTime duration = params.has("duration")
                                      ? timelineTime(sequence, params, "duration")
                                      : RationalTime{0, sequence.frameRate()};
    if (at.frames() < 0) {
        invalidParams("\"at\" is before the start of the sequence");
    }
    if (duration.frames() < 0) {
        invalidParams("\"duration\" is negative");
    }
    std::set<std::uint64_t> before;
    for (const model::Marker& marker : sequence.markers()) {
        before.insert(marker.id.value());
    }

    run(context, edit::makeAddMarker(context.project, sequenceId, at, duration,
                                     params.string("name", std::string{}),
                                     int32Param(params, "colour", 0, 0)));

    model::MarkerId added;
    for (const model::Marker& marker : sequenceIn(context, sequenceId).markers()) {
        if (!before.contains(marker.id.value())) {
            added = marker.id;
        }
    }
    return Json{{"marker", encode(Kind::Marker, added)}};
}

Json markersUpdate(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::Marker& marker = markerIn(sequence, params.marker("marker"));
    // What is not given keeps its value: an update names only what changes.
    run(context, edit::makeUpdateMarker(context.project, sequence.id(), marker.id,
                                        params.string("name", marker.name),
                                        params.string("note", marker.note),
                                        int32Param(params, "colour", marker.colour, 0)));
    return Json::object();
}

Json markersRemove(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::Marker& marker = markerIn(sequence, params.marker("marker"));
    run(context, edit::makeRemoveMarker(context.project, sequence.id(), marker.id));
    return Json::object();
}

// --- transitions ------------------------------------------------------------

Json transitionsAddDissolve(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::SequenceId sequenceId = sequence.id();
    const model::TrackId trackId = trackIn(sequence, params.track("track")).id();
    const RationalTime at = timelineTime(sequence, params, "at");
    const RationalTime duration = timelineTime(sequence, params, "duration");
    std::set<std::uint64_t> before;
    for (const model::Transition& transition : trackIn(sequence, trackId).transitions()) {
        before.insert(transition.id.value());
    }

    run(context, edit::makeAddCrossDissolve(context.project, {sequenceId, trackId}, at, duration));

    model::TransitionId added;
    for (const model::Transition& transition :
         trackIn(sequenceIn(context, sequenceId), trackId).transitions()) {
        if (!before.contains(transition.id.value())) {
            added = transition.id;
        }
    }
    return Json{{"transition", encode(Kind::Transition, added)}};
}

Json transitionsRemove(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::TransitionId id = params.transition("transition");
    const model::TrackId track = trackOfTransition(sequence, id);
    run(context, edit::makeRemoveTransition(context.project, {sequence.id(), track}, id));
    return Json::object();
}

// --- transactions -----------------------------------------------------------

Json transactionBegin(Context& context, const Params& /*params*/) {
    if (context.transactionStart) {
        invalidState("a transaction is already open; transactions do not nest");
    }
    // Broken first, so the first edit inside cannot fold into whatever came
    // before the transaction.
    context.commands.breakMerge();
    context.commands.beginGroup();
    context.transactionStart = context.commands.position();
    return Json::object();
}

Json transactionCommit(Context& context, const Params& /*params*/) {
    if (!context.transactionStart) {
        invalidState("there is no transaction to commit");
    }
    endTransaction(context, true);
    return Json::object();
}

Json transactionAbort(Context& context, const Params& /*params*/) {
    if (!context.transactionStart) {
        invalidState("there is no transaction to abort");
    }
    endTransaction(context, false);
    return Json::object();
}

// --- The table --------------------------------------------------------------

constexpr ParamSpec kSequence{"sequence", "id:sequence", true};

constexpr ParamSpec kOpenParams[]{{"path", "string", true}};
constexpr ParamSpec kSaveParams[]{{"path", "string", false}};
constexpr ParamSpec kImportParams[]{{"path", "string", true}, {"name", "string", false}};
constexpr ParamSpec kCreateSequenceParams[]{{"name", "string", true},
                                            {"rate", "rate", true},
                                            {"width", "integer", true},
                                            {"height", "integer", true}};
constexpr ParamSpec kAddTrackParams[]{
    kSequence, {"kind", "enum:video|audio", true}, {"name", "string", false}};
constexpr ParamSpec kRemoveTrackParams[]{kSequence, {"track", "id:track", true}};
constexpr ParamSpec kPlaceParams[]{kSequence,
                                   {"track", "id:track", true},
                                   {"media", "id:media", true},
                                   {"at", "time", true},
                                   {"sourceIn", "time", false},
                                   {"duration", "time", false},
                                   {"mode", "enum:overwrite|insert", false},
                                   {"name", "string", false}};
constexpr ParamSpec kMoveParams[]{
    kSequence, {"clip", "id:clip", true}, {"to", "time", true}, {"track", "id:track", false}};
constexpr ParamSpec kTrimParams[]{kSequence,
                                  {"clip", "id:clip", true},
                                  {"edge", "enum:in|out", true},
                                  {"delta", "time", true},
                                  {"ripple", "boolean", false}};
constexpr ParamSpec kRazorParams[]{kSequence, {"track", "id:track", true}, {"at", "time", true}};
constexpr ParamSpec kRemoveClipsParams[]{
    kSequence, {"clips", "ids:clip", true}, {"ripple", "boolean", false}};
constexpr ParamSpec kLinkParams[]{kSequence, {"clips", "ids:clip", true}};
constexpr ParamSpec kUnlinkParams[]{kSequence, {"clip", "id:clip", true}};
constexpr ParamSpec kEnableParams[]{
    kSequence, {"clip", "id:clip", true}, {"enabled", "boolean", true}};
constexpr ParamSpec kAddMarkerParams[]{kSequence,
                                       {"at", "time", true},
                                       {"duration", "time", false},
                                       {"name", "string", false},
                                       {"colour", "integer", false}};
constexpr ParamSpec kUpdateMarkerParams[]{kSequence,
                                          {"marker", "id:marker", true},
                                          {"name", "string", false},
                                          {"note", "string", false},
                                          {"colour", "integer", false}};
constexpr ParamSpec kRemoveMarkerParams[]{kSequence, {"marker", "id:marker", true}};
constexpr ParamSpec kDissolveParams[]{
    kSequence, {"track", "id:track", true}, {"at", "time", true}, {"duration", "time", true}};
constexpr ParamSpec kRemoveTransitionParams[]{kSequence, {"transition", "id:transition", true}};

constexpr ApiVersion v1_0{1, 0};
constexpr std::span<const ParamSpec> kNoParams{};

const std::array kMethods{
    Method{"api.version", v1_0, "The catalogue's version.", kNoParams, "{major, minor}", false,
           apiVersion},
    Method{"api.methods", v1_0, "Every method, with its parameters.", kNoParams,
           "{methods: [method]}", false, apiMethods},

    Method{"project.open", v1_0,
           "Open a project file in place of the one open now, and start its undo history afresh.",
           kOpenParams, "{}", true, projectOpen},
    Method{"project.save", v1_0,
           "Save the project, to its own file or to the path given, which becomes its file.",
           kSaveParams, "{path}", true, projectSave},
    Method{"project.describe", v1_0,
           "Every sequence, with its tracks, clips and markers, and "
           "every media file in the project.",
           kNoParams, "{sequences: [sequence], media: [media], activeSequence}", false,
           projectDescribe},

    Method{"media.import", v1_0, "Read a media file and add it to the project.", kImportParams,
           "media", false, mediaImport},
    Method{"media.list", v1_0, "Every media file in the project.", kNoParams, "{media: [media]}",
           false, mediaList},

    Method{"sequences.create", v1_0, "Add a sequence with no tracks.", kCreateSequenceParams,
           "{sequence}", false, sequencesCreate},
    Method{"tracks.add", v1_0, "Add a video or audio track to a sequence.", kAddTrackParams,
           "{track}", false, tracksAdd},
    Method{"tracks.remove", v1_0, "Remove a track and everything on it.", kRemoveTrackParams, "{}",
           false, tracksRemove},

    Method{"clips.place", v1_0,
           "Put part of a media file on a track: over what is there, or pushing it later. Times "
           "on the timeline must fall on the sequence's frames; sourceIn is taken to the "
           "nearest frame of the file.",
           kPlaceParams, "{clip}", false, clipsPlace},
    Method{"clips.move", v1_0,
           "Move a clip to a new start, and to another track if one is given; anything linked "
           "to it moves by the same amount.",
           kMoveParams, "{}", false, clipsMove},
    Method{"clips.trim", v1_0,
           "Move one edge of a clip by delta; a ripple trim moves what follows it too.",
           kTrimParams, "{}", false, clipsTrim},
    Method{"clips.razor", v1_0, "Cut the clip on a track at a time into two.", kRazorParams,
           "{clips: [left, right]}", false, clipsRazor},
    Method{"clips.remove", v1_0, "Remove clips, leaving gaps or, with ripple, closing them.",
           kRemoveClipsParams, "{}", false, clipsRemove},
    Method{"clips.link", v1_0, "Link clips so they move, trim and are removed together.",
           kLinkParams, "{}", false, clipsLink},
    Method{"clips.unlink", v1_0, "Break the link group a clip is in.", kUnlinkParams, "{}", false,
           clipsUnlink},
    Method{"clips.setEnabled", v1_0, "Switch a clip on or off without moving it.", kEnableParams,
           "{}", false, clipsSetEnabled},

    Method{"markers.add", v1_0, "Add a marker; a duration of zero makes a one-frame marker.",
           kAddMarkerParams, "{marker}", false, markersAdd},
    Method{"markers.update", v1_0, "Change a marker's name, note or colour; the rest stays.",
           kUpdateMarkerParams, "{}", false, markersUpdate},
    Method{"markers.remove", v1_0, "Remove a marker.", kRemoveMarkerParams, "{}", false,
           markersRemove},

    Method{"transitions.addDissolve", v1_0,
           "Add a cross dissolve across the cut nearest a time; both clips need handles.",
           kDissolveParams, "{transition}", false, transitionsAddDissolve},
    Method{"transitions.remove", v1_0, "Remove a transition.", kRemoveTransitionParams, "{}", false,
           transitionsRemove},

    Method{"transaction.begin", v1_0,
           "Start gathering edits into one undo step. Transactions do not nest.", kNoParams, "{}",
           false, transactionBegin},
    Method{"transaction.commit", v1_0, "Keep the open transaction's edits.", kNoParams, "{}", false,
           transactionCommit},
    Method{"transaction.abort", v1_0, "Undo every edit made since the transaction began.",
           kNoParams, "{}", false, transactionAbort},
};

}  // namespace

void endTransaction(Context& context, bool keep) {
    const std::size_t start = *context.transactionStart;
    context.commands.endGroup();
    context.commands.breakMerge();
    context.transactionStart.reset();
    if (keep) {
        return;
    }
    // Back to where it began, however many steps that is. A transaction that
    // imported media and then cut it is two steps today -- a project edit and
    // a sequence edit do not fold into one -- and abort has to take both.
    while (context.commands.position() > start && context.commands.undo(context.project)) {
    }
}

std::span<const Method> methods() {
    return kMethods;
}

const Method* findMethod(std::string_view name) {
    const auto found = std::find_if(kMethods.begin(), kMethods.end(),
                                    [name](const Method& method) { return method.name == name; });
    return found == kMethods.end() ? nullptr : &*found;
}

Json describeMethods() {
    Json out = Json::array();
    for (const Method& method : kMethods) {
        Json params = Json::array();
        for (const ParamSpec& param : method.params) {
            params.push_back(Json{{"name", std::string{param.name}},
                                  {"type", std::string{param.type}},
                                  {"required", param.required}});
        }
        out.push_back(Json{{"name", std::string{method.name}},
                           {"since", std::to_string(method.since.major) + "." +
                                         std::to_string(method.since.minor)},
                           {"stable", !method.name.starts_with("experimental.")},
                           {"summary", std::string{method.summary}},
                           {"params", std::move(params)},
                           {"returns", std::string{method.returns}},
                           {"needsProjectFile", method.needsFile}});
    }
    return out;
}

}  // namespace zaro::script::detail
