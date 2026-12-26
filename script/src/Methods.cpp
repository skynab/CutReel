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
#include <filesystem>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/io/ProjectIo.h"
#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/model/Animation.h"
#include "zaro/core/model/ClipEffects.h"
#include "zaro/core/model/Effect.h"
#include "zaro/core/model/Sequence.h"
#include "zaro/core/model/Transition.h"
#include "zaro/core/time/TimeRange.h"
#include "zaro/ui/Actions.h"

#include "Catalogue.h"
#include "Jobs.h"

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
    ++context.edits;
}

// --- Names ------------------------------------------------------------------
//
// The catalogue's own names for the model's enums: its own rather than the
// project file's, so either can be renamed for its own reasons without the
// other noticing. Each table is the whole of what its `enum:` parameter type
// lists, in the same order.

template <typename T>
struct Named {
    std::string_view name;
    T value;
};

constexpr Named<model::BlendMode> kBlendModes[]{{"normal", model::BlendMode::Normal},
                                                {"add", model::BlendMode::Add},
                                                {"multiply", model::BlendMode::Multiply},
                                                {"screen", model::BlendMode::Screen}};

constexpr Named<model::Interpolation> kInterpolations[]{{"hold", model::Interpolation::Hold},
                                                        {"linear", model::Interpolation::Linear},
                                                        {"bezier", model::Interpolation::Bezier}};

/// What a keyframe can drive. Left out: the mask offset, the stabiliser's
/// curves and the time remap, which analysis and their own panels write, and
/// the text reveal, which has its own presets. Each can arrive as an addition
/// when a script has a use for it.
constexpr Named<model::Param> kParams[]{{"positionX", model::Param::PositionX},
                                        {"positionY", model::Param::PositionY},
                                        {"scaleX", model::Param::ScaleX},
                                        {"scaleY", model::Param::ScaleY},
                                        {"rotation", model::Param::RotationDegrees},
                                        {"anchorX", model::Param::AnchorX},
                                        {"anchorY", model::Param::AnchorY},
                                        {"opacity", model::Param::Opacity},
                                        {"cropLeft", model::Param::CropLeft},
                                        {"cropRight", model::Param::CropRight},
                                        {"cropTop", model::Param::CropTop},
                                        {"cropBottom", model::Param::CropBottom},
                                        {"gainDb", model::Param::GainDb},
                                        {"pan", model::Param::Pan},
                                        {"temperature", model::Param::Temperature},
                                        {"tint", model::Param::Tint},
                                        {"exposure", model::Param::Exposure},
                                        {"contrast", model::Param::Contrast},
                                        {"saturation", model::Param::Saturation}};

constexpr Named<model::EffectKind> kEffectKinds[]{{"blur", model::EffectKind::Blur},
                                                  {"sharpen", model::EffectKind::Sharpen},
                                                  {"distort", model::EffectKind::Distort}};

constexpr Named<model::EffectParam> kEffectParams[]{{"radius", model::EffectParam::Radius},
                                                    {"amount", model::EffectParam::Amount},
                                                    {"curvature", model::EffectParam::Curvature},
                                                    {"zoom", model::EffectParam::Zoom}};

constexpr Named<model::TransitionKind> kTransitionKinds[]{
    {"crossDissolve", model::TransitionKind::CrossDissolve},
    {"wipe", model::TransitionKind::Wipe},
    {"slide", model::TransitionKind::Slide},
    {"iris", model::TransitionKind::Iris},
    {"zoom", model::TransitionKind::Zoom},
    {"push", model::TransitionKind::Push},
    {"dipToBlack", model::TransitionKind::DipToBlack}};

constexpr Named<model::TransitionDirection> kDirections[]{
    {"right", model::TransitionDirection::Right},
    {"left", model::TransitionDirection::Left},
    {"down", model::TransitionDirection::Down},
    {"up", model::TransitionDirection::Up}};

/// The value a name stands for. The parameter's `enum:` type has already
/// refused anything else, so a miss here is a table out of step with its type.
template <typename T, std::size_t N>
T valueNamed(const Named<T> (&table)[N], std::string_view name) {
    for (const Named<T>& each : table) {
        if (each.name == name) {
            return each.value;
        }
    }
    invalidParams("\"" + std::string{name} + "\" is not a name this catalogue knows");
}

/// The name of a value, or nothing for one the catalogue does not offer.
template <typename T, std::size_t N>
std::optional<std::string_view> nameOf(const Named<T> (&table)[N], T value) {
    for (const Named<T>& each : table) {
        if (each.value == value) {
            return each.name;
        }
    }
    return std::nullopt;
}

template <typename T, std::size_t N>
Json nameOrNull(const Named<T> (&table)[N], T value) {
    const auto name = nameOf(table, value);
    return name ? Json(std::string{*name}) : Json(nullptr);
}

/// Refuse a call that would change nothing. An undo step that undoes nothing
/// is one somebody presses undo on and sees no difference.
void requireAny(const Params& params, std::initializer_list<std::string_view> names) {
    for (const std::string_view name : names) {
        if (params.has(name)) {
            return;
        }
    }
    std::string list;
    for (const std::string_view name : names) {
        list += (list.empty() ? "\"" : ", \"") + std::string{name} + "\"";
    }
    invalidParams("give at least one of " + list);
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

Json describeClip(const model::Clip& clip) {
    return Json{{"id", encode(Kind::Clip, clip.id)},
                {"name", clip.name},
                {"media", encode(Kind::Media, clip.source)},
                {"start", encodeTime(clip.start())},
                {"duration", encodeTime(clip.timelineRange.duration())},
                {"sourceStart", encodeTime(clip.sourceRange.start())},
                {"enabled", clip.enabled},
                {"link", encode(Kind::Link, clip.link)}};
}

Json describeTrack(const Track& track) {
    Json clips = Json::array();
    for (const model::Clip& clip : track.clips()) {
        clips.push_back(describeClip(clip));
    }
    Json transitions = Json::array();
    for (const model::Transition& transition : track.transitions()) {
        transitions.push_back(Json{{"id", encode(Kind::Transition, transition.id)},
                                   {"start", encodeTime(transition.range.start())},
                                   {"duration", encodeTime(transition.range.duration())},
                                   {"kind", nameOrNull(kTransitionKinds, transition.kind)},
                                   {"direction", nameOrNull(kDirections, transition.direction)}});
    }
    return Json{{"id", encode(Kind::Track, track.id())},
                {"kind", track.kind() == TrackKind::Video ? "video" : "audio"},
                {"name", track.name()},
                {"locked", track.isLocked()},
                {"muted", track.isMuted()},
                {"soloed", track.isSoloed()},
                {"gainDb", track.gainDb()},
                {"pan", track.pan()},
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
    ++context.edits;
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

// --- A clip's properties ----------------------------------------------------

/// The clip a request names, found on whichever track it is on.
struct Found {
    const Sequence& sequence;
    edit::ClipRef ref;
    const model::Clip& clip;

    [[nodiscard]] edit::EditTarget target() const { return {sequence.id(), ref.track}; }
};

Found clipOf(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const edit::ClipRef ref = clipIn(sequence, params.clip("clip"));
    return Found{sequence, ref, *sequence.findTrack(ref.track)->find(ref.clip)};
}

Json describeEffect(const model::Effect& effect) {
    Json values = Json::object();
    for (const model::EffectParamInfo& info : model::parametersOf(effect.kind)) {
        if (const auto name = nameOf(kEffectParams, info.param)) {
            values[std::string{*name}] = effect.value(info.param);
        }
    }
    return Json{{"kind", nameOrNull(kEffectKinds, effect.kind)},
                {"enabled", effect.enabled},
                {"values", std::move(values)}};
}

Json clipsDescribe(Context& context, const Params& params) {
    const Found found = clipOf(context, params);
    const model::Clip& clip = found.clip;
    Json out = describeClip(clip);
    out["track"] = encode(Kind::Track, found.ref.track);
    const model::Transform& transform = clip.transform;
    out["transform"] = Json{{"positionX", transform.positionX},
                            {"positionY", transform.positionY},
                            {"scaleX", transform.scaleX},
                            {"scaleY", transform.scaleY},
                            {"rotation", transform.rotationDegrees},
                            {"anchorX", transform.anchorX},
                            {"anchorY", transform.anchorY},
                            {"opacity", transform.opacity}};
    out["blendMode"] = nameOrNull(kBlendModes, clip.blend);
    out["audio"] = Json{{"gainDb", clip.gainDb}, {"pan", clip.pan}};
    Json effects = Json::array();
    for (const model::Effect& effect : clip.effects) {
        effects.push_back(describeEffect(effect));
    }
    out["effects"] = std::move(effects);
    // At their times on the timeline, where a script placed them. The model
    // keeps them in the clip's source time (ADR-008), which no script should
    // have to know about.
    Json keyframes = Json::array();
    for (const Named<model::Param>& param : kParams) {
        const model::Curve* curve = clip.animation.find(param.value);
        if (curve == nullptr || curve->empty()) {
            continue;
        }
        Json keys = Json::array();
        for (const model::Keyframe& key : curve->keyframes()) {
            keys.push_back(Json{{"at", encodeTime(clip.timelineTimeOf(key.time))},
                                {"value", key.value},
                                {"interpolation", nameOrNull(kInterpolations, key.interpolation)}});
        }
        keyframes.push_back(Json{{"param", std::string{param.name}}, {"keys", std::move(keys)}});
    }
    out["keyframes"] = std::move(keyframes);
    return out;
}

Json clipsSetTransform(Context& context, const Params& params) {
    requireAny(params, {"positionX", "positionY", "scaleX", "scaleY", "rotation", "anchorX",
                        "anchorY", "opacity"});
    const Found found = clipOf(context, params);
    model::Transform transform = found.clip.transform;
    transform.positionX = params.number("positionX", transform.positionX);
    transform.positionY = params.number("positionY", transform.positionY);
    transform.scaleX = params.number("scaleX", transform.scaleX);
    transform.scaleY = params.number("scaleY", transform.scaleY);
    transform.rotationDegrees = params.number("rotation", transform.rotationDegrees);
    transform.anchorX = params.number("anchorX", transform.anchorX);
    transform.anchorY = params.number("anchorY", transform.anchorY);
    transform.opacity = params.number("opacity", transform.opacity);
    if (transform.opacity < 0.0 || transform.opacity > 1.0) {
        invalidParams("\"opacity\" runs from 0 to 1");
    }
    run(context,
        edit::makeSetTransform(context.project, found.target(), found.ref.clip, transform));
    return Json::object();
}

Json clipsSetBlendMode(Context& context, const Params& params) {
    const Found found = clipOf(context, params);
    run(context, edit::makeSetBlendMode(context.project, found.target(), found.ref.clip,
                                        valueNamed(kBlendModes, params.string("mode"))));
    return Json::object();
}

double panParam(const Params& params, double fallback) {
    const double pan = params.number("pan", fallback);
    if (pan < -1.0 || pan > 1.0) {
        invalidParams("\"pan\" runs from -1, all left, to 1, all right");
    }
    return pan;
}

Json clipsSetAudio(Context& context, const Params& params) {
    requireAny(params, {"gainDb", "pan"});
    const Found found = clipOf(context, params);
    run(context, edit::makeSetClipAudio(context.project, found.target(), found.ref.clip,
                                        params.number("gainDb", found.clip.gainDb),
                                        panParam(params, found.clip.pan)));
    return Json::object();
}

// --- Effects ----------------------------------------------------------------

/// Set an effect's values from its `numbers` parameter, each checked against
/// what that kind of effect takes and the range it takes it in.
void applyEffectValues(model::Effect& effect, const Params& params) {
    const auto infos = model::parametersOf(effect.kind);
    for (const auto& [name, value] : params.numbers("values")) {
        bool known = false;
        for (const Named<model::EffectParam>& each : kEffectParams) {
            if (each.name != name) {
                continue;
            }
            for (const model::EffectParamInfo& info : infos) {
                if (info.param != each.value) {
                    continue;
                }
                known = true;
                if (value < info.minimum || value > info.maximum) {
                    invalidParams("\"" + name + "\" runs from " + std::to_string(info.minimum) +
                                  " to " + std::to_string(info.maximum));
                }
                effect.setValue(each.value, value);
            }
        }
        if (!known) {
            invalidParams("a " + std::string{*nameOf(kEffectKinds, effect.kind)} +
                          " has no value called \"" + name + "\"");
        }
    }
}

std::size_t effectIndex(const Found& found, const Params& params) {
    const std::int64_t index = params.integer("index");
    if (index < 0 || static_cast<std::size_t>(index) >= found.clip.effects.size()) {
        notFound(encodeId(Kind::Clip, found.ref.clip.value()) + " has no effect at index " +
                 std::to_string(index));
    }
    return static_cast<std::size_t>(index);
}

Json effectsAdd(Context& context, const Params& params) {
    const Found found = clipOf(context, params);
    model::Effect effect;
    effect.kind = valueNamed(kEffectKinds, params.string("kind"));
    effect.enabled = params.boolean("enabled", true);
    applyEffectValues(effect, params);
    std::vector<model::Effect> effects = found.clip.effects;
    effects.push_back(std::move(effect));
    const std::size_t index = effects.size() - 1;
    run(context, edit::makeSetEffects(context.project, found.target(), found.ref.clip, effects));
    return Json{{"index", index}};
}

Json effectsUpdate(Context& context, const Params& params) {
    requireAny(params, {"enabled", "values"});
    const Found found = clipOf(context, params);
    const std::size_t index = effectIndex(found, params);
    std::vector<model::Effect> effects = found.clip.effects;
    effects[index].enabled = params.boolean("enabled", effects[index].enabled);
    applyEffectValues(effects[index], params);
    run(context, edit::makeSetEffects(context.project, found.target(), found.ref.clip, effects));
    return Json::object();
}

Json effectsRemove(Context& context, const Params& params) {
    const Found found = clipOf(context, params);
    const std::size_t index = effectIndex(found, params);
    std::vector<model::Effect> effects = found.clip.effects;
    effects.erase(effects.begin() + static_cast<std::ptrdiff_t>(index));
    run(context, edit::makeSetEffects(context.project, found.target(), found.ref.clip, effects));
    return Json::object();
}

// --- Keyframes --------------------------------------------------------------

/// Where in the clip's source a keyframe at timeline time `at` goes. Asked in
/// timeline time because that is where a script means it; stored in source
/// time because that is what keeps it on its frame through a trim (ADR-008).
time::RationalTime keyframeSourceTime(const Found& found, const Params& params) {
    const RationalTime at = timelineTime(found.sequence, params, "at");
    if (!found.clip.timelineRange.contains(at)) {
        invalidParams("\"at\" is outside the clip, where nothing reads a keyframe");
    }
    return found.clip.baseSourceTimeAt(at);
}

Json keyframesSet(Context& context, const Params& params) {
    const Found found = clipOf(context, params);
    run(context, edit::makeSetKeyframe(
                     context.project, found.target(), found.ref.clip,
                     valueNamed(kParams, params.string("param")), keyframeSourceTime(found, params),
                     params.number("value", 0.0),
                     valueNamed(kInterpolations, params.string("interpolation", "linear"))));
    return Json::object();
}

Json keyframesRemove(Context& context, const Params& params) {
    const Found found = clipOf(context, params);
    run(context, edit::makeRemoveKeyframe(context.project, found.target(), found.ref.clip,
                                          valueNamed(kParams, params.string("param")),
                                          keyframeSourceTime(found, params)));
    return Json::object();
}

// --- More of a track, and of a transition -----------------------------------

Json tracksSetAudio(Context& context, const Params& params) {
    requireAny(params, {"muted", "soloed", "gainDb", "pan"});
    const Sequence& sequence = sequenceOf(context, params);
    const Track& track = trackIn(sequence, params.track("track"));
    edit::TrackState state{track.isMuted(), track.isSoloed(), track.gainDb(), track.pan()};
    state.muted = params.boolean("muted", state.muted);
    state.soloed = params.boolean("soloed", state.soloed);
    state.gainDb = params.number("gainDb", state.gainDb);
    state.pan = panParam(params, state.pan);
    run(context, edit::makeSetTrackState(context.project, sequence.id(), track.id(), state));
    return Json::object();
}

Json tracksSetLocked(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const Track& track = trackIn(sequence, params.track("track"));
    run(context, edit::makeSetTrackLock(context.project, sequence.id(), track.id(),
                                        params.boolean("locked", true), track.isSyncLocked()));
    return Json::object();
}

Json tracksRename(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const Track& track = trackIn(sequence, params.track("track"));
    run(context,
        edit::makeRenameTrack(context.project, sequence.id(), track.id(), params.string("name")));
    return Json::object();
}

Json transitionsSetRange(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::TransitionId id = params.transition("transition");
    const model::TrackId track = trackOfTransition(sequence, id);
    const TimeRange range{timelineTime(sequence, params, "start"),
                          timelineTime(sequence, params, "duration")};
    run(context, edit::makeSetTransitionRange(context.project, {sequence.id(), track}, id, range));
    return Json::object();
}

Json transitionsSetKind(Context& context, const Params& params) {
    const Sequence& sequence = sequenceOf(context, params);
    const model::TransitionId id = params.transition("transition");
    const model::TrackId track = trackOfTransition(sequence, id);
    const model::Transition& transition = *sequence.findTrack(track)->findTransition(id);
    const model::TransitionDirection direction =
        params.has("direction") ? valueNamed(kDirections, params.string("direction"))
                                : transition.direction;
    run(context, edit::makeSetTransitionKind(context.project, {sequence.id(), track}, id,
                                             valueNamed(kTransitionKinds, params.string("kind")),
                                             direction));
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

// --- render -----------------------------------------------------------------

Json renderStart(Context& context, const Params& params) {
    if (context.jobs == nullptr) {
        refusedAs("unsupported", "this session cannot render");
    }
    const Sequence& sequence = sequenceOf(context, params);
    const std::int64_t length = sequence.duration().frames();
    const std::int64_t start =
        params.has("start") ? timelineTime(sequence, params, "start").frames() : 0;
    const std::int64_t end =
        params.has("end") ? timelineTime(sequence, params, "end").frames() : length;
    if (length == 0) {
        invalidState("there is nothing in " + encodeId(Kind::Sequence, sequence.id().value()) +
                     " to render");
    }
    if (start < 0) {
        invalidParams("\"start\" is before the sequence begins");
    }
    if (end > length) {
        invalidParams("\"end\" is past the end of the sequence, at frame " +
                      std::to_string(length));
    }
    if (end <= start) {
        invalidParams("\"end\" has to come after \"start\"");
    }

    RenderSpec spec;
    spec.sequence = sequence.id();
    spec.path = params.string("path");
    if (spec.path.empty()) {
        invalidParams("\"path\" is empty");
    }
    // A frame number in the name makes it a picture sequence, a file per
    // frame. A job writes beside its target and moves the finished file over
    // it; a thousand files cannot be moved into place at once, so a render
    // stopped halfway would leave half a sequence that looks delivered.
    if (spec.path.find('%') != std::string::npos) {
        refusedAs("unsupported", spec.path +
                                     " names a picture sequence, which a script cannot render: "
                                     "its frames cannot all be moved into place at once");
    }
    std::error_code code;
    if (!params.boolean("replace", false) && std::filesystem::exists(spec.path, code)) {
        refusedAs("already-exists",
                  spec.path + " is already there; say \"replace\": true to write over it");
    }
    spec.startFrame = start;
    spec.frameCount = end - start;
    spec.audio = params.boolean("audio", true);
    spec.allowCopy = params.boolean("copy", true);
    spec.videoCodec = params.string("videoCodec", {});
    spec.audioCodec = params.string("audioCodec", {});
    spec.videoBitRate = params.integer("bitRate", 0);
    if (spec.videoBitRate < 0) {
        invalidParams("\"bitRate\" is out of range");
    }
    spec.width = int32Param(params, "width", 0, 0);
    spec.height = int32Param(params, "height", 0, 0);
    // One role's sound, a stem: the mix with every other role left out.
    if (params.has("role")) {
        const std::string named = params.string("role");
        model::AudioRole role{};
        if (!model::audioRoleFromString(named.c_str(), role)) {
            invalidParams("\"role\" is " + named +
                          ", which is not a role: dialogue, music, effects, ambience or "
                          "unassigned");
        }
        if (!spec.audio) {
            invalidParams("\"role\" picks which sound to render, and \"audio\" is false");
        }
        spec.role = role;
    }
    // A file that cannot hold it is refused by the renderer, naming its codec,
    // when the job opens it: only the encoder knows what a codec can carry.
    spec.alpha = params.boolean("alpha", false);
    // A depth, or zero for the file's own. Only one no file is written at is
    // refused here. Whether this file's codec holds it is the renderer's to
    // say, naming the codec, when the job opens: the same rule as alpha.
    spec.bitDepth = int32Param(params, "bitDepth", 0, 0);
    if (spec.bitDepth != 0 && spec.bitDepth != 8 && spec.bitDepth != 10 && spec.bitDepth != 12 &&
        spec.bitDepth != 16) {
        invalidParams("\"bitDepth\" is " + std::to_string(spec.bitDepth) +
                      ", and a picture is 8, 10, 12 or 16 bits a channel, or 0 for the file's "
                      "own");
    }

    if (const auto& prepare = context.jobs->renderer().prepare; prepare) {
        if (const Status ready = prepare(); !ready) {
            refused(ready.error());
        }
    }
    // A copy: the script goes on editing while it renders, and what is
    // rendered is the project as it stood when it asked.
    const std::uint64_t job = context.jobs->add(context.project, std::move(spec));
    return Json{{"job", encodeId(Kind::Job, job)}, {"frames", end - start}};
}

JobView jobOf(Context& context, const Params& params) {
    const std::uint64_t id = params.job("job");
    auto found = context.jobs != nullptr ? context.jobs->find(id) : std::nullopt;
    if (!found) {
        notFound("there is no " + encodeId(Kind::Job, id) + " in this session");
    }
    return *found;
}

Json renderStatus(Context& context, const Params& params) {
    const JobView job = jobOf(context, params);
    Json error = nullptr;
    if (job.error) {
        error = Json{{"code", std::string{errorCodeName(job.error->code())}},
                     {"message", job.error->message()}};
    }
    return Json{{"job", encodeId(Kind::Job, job.id)},
                {"state", std::string{jobStateName(job.state)}},
                {"path", job.path},
                {"framesDone", job.progress.framesDone},
                {"framesTotal", job.progress.framesTotal},
                {"elapsedSeconds", job.progress.elapsedSeconds},
                {"error", std::move(error)}};
}

Json renderCancel(Context& context, const Params& params) {
    const JobView job = jobOf(context, params);
    if (!context.jobs->cancel(job.id)) {
        invalidState(encodeId(Kind::Job, job.id) + " has already finished");
    }
    return Json::object();
}

// --- actions ----------------------------------------------------------------

Json actionsList(Context& context, const Params& /*params*/) {
    Json actions = Json::array();
    for (const ui::ActionInfo& action : ui::allActions()) {
        if (action.scriptable) {
            actions.push_back(Json{{"id", std::string{action.id}},
                                   {"label", std::string{action.label}},
                                   {"category", std::string{action.category}}});
        }
    }
    return Json{{"actions", std::move(actions)},
                {"runnable", static_cast<bool>(context.editor.run)}};
}

Json actionsRun(Context& context, const Params& params) {
    const std::string id = params.string("action");
    const ui::ActionInfo* action = ui::findAction(id);
    if (action == nullptr) {
        notFound("there is no action called \"" + id + "\"");
    }
    if (!action->scriptable) {
        refusedAs("unsupported", id + " is not one a script may run: it asks something first, "
                                      "or does what a script must not; actions.list has the rest");
    }
    if (!context.editor.run) {
        refusedAs("unsupported", "only the editor has actions to run");
    }
    // Its own undo step, as every call outside a transaction is.
    if (!context.transactionStart) {
        context.commands.breakMerge();
    }
    auto ran = context.editor.run(id);
    if (!ran) {
        refused(ran.error());
    }
    Json messages = Json::array();
    for (const ActionMessage& message : *ran) {
        messages.push_back(
            Json{{"title", message.title}, {"text", message.text}, {"warning", message.warning}});
    }
    return Json{{"messages", std::move(messages)}};
}

// --- editor -----------------------------------------------------------------

const Editor& editorOf(Context& context) {
    if (!context.editor.view || !context.editor.setPlayhead || !context.editor.select) {
        refusedAs("unsupported", "only the editor has a playhead and a selection");
    }
    return context.editor;
}

Json describeView(Context& context, const EditorView& view) {
    Json selection = Json::array();
    for (const edit::ClipRef& each : view.selection) {
        selection.push_back(encode(Kind::Clip, each.clip));
    }
    // In the sequence's frames, as its clips' times are, whatever rate the
    // editor happens to keep it in: a script compares the playhead with a
    // clip's start, and 0@24 beside a clip at 0@25 reads as a question.
    RationalTime playhead = view.playhead;
    if (const Sequence* sequence = context.project.findSequence(view.sequence);
        sequence != nullptr) {
        playhead = playhead.rescaledTo(sequence->frameRate());
    }
    return Json{{"sequence", encode(Kind::Sequence, view.sequence)},
                {"playhead", encodeTime(playhead)},
                {"selection", std::move(selection)}};
}

Json editorDescribe(Context& context, const Params& /*params*/) {
    return describeView(context, editorOf(context).view());
}

Json editorSetPlayhead(Context& context, const Params& params) {
    const Editor& editor = editorOf(context);
    const Sequence& sequence = sequenceIn(context, editor.view().sequence);
    const RationalTime at = timelineTime(sequence, params, "at");
    // On a frame there is a picture of: the last is one before the end. The
    // window would move a playhead put anywhere else, and a script told one
    // place and left at another has been rounded without being asked.
    const std::int64_t last = std::max<std::int64_t>(0, sequence.duration().frames() - 1);
    if (at.frames() < 0 || at.frames() > last) {
        invalidParams("\"at\" is off the sequence: its frames run from 0 to " +
                      std::to_string(last));
    }
    editor.setPlayhead(at);
    return describeView(context, editor.view());
}

Json editorSelect(Context& context, const Params& params) {
    const Editor& editor = editorOf(context);
    const Sequence& sequence = sequenceIn(context, editor.view().sequence);
    std::vector<edit::ClipRef> wanted;
    if (params.has("clips")) {
        for (const model::ClipId id : params.clips("clips")) {
            const edit::ClipRef found = clipIn(sequence, id);
            if (std::none_of(wanted.begin(), wanted.end(),
                             [&](const edit::ClipRef& each) { return each.clip == id; })) {
                wanted.push_back(found);
            }
        }
    }
    editor.select(wanted);
    return describeView(context, editor.view());
}

// --- The table --------------------------------------------------------------

constexpr ApiVersion v1_0{1, 0};
constexpr ApiVersion v1_1{1, 1};
constexpr ApiVersion v1_2{1, 2};
constexpr ApiVersion v1_3{1, 3};
constexpr ApiVersion v1_4{1, 4};
constexpr ApiVersion v1_5{1, 5};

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

constexpr ParamSpec kClipParams[]{kSequence, {"clip", "id:clip", true}};
constexpr ParamSpec kTransformParams[]{kSequence,
                                       {"clip", "id:clip", true},
                                       {"positionX", "number", false},
                                       {"positionY", "number", false},
                                       {"scaleX", "number", false},
                                       {"scaleY", "number", false},
                                       {"rotation", "number", false},
                                       {"anchorX", "number", false},
                                       {"anchorY", "number", false},
                                       {"opacity", "number", false}};
constexpr ParamSpec kBlendParams[]{
    kSequence, {"clip", "id:clip", true}, {"mode", "enum:normal|add|multiply|screen", true}};
constexpr ParamSpec kClipAudioParams[]{
    kSequence, {"clip", "id:clip", true}, {"gainDb", "number", false}, {"pan", "number", false}};
constexpr ParamSpec kAddEffectParams[]{kSequence,
                                       {"clip", "id:clip", true},
                                       {"kind", "enum:blur|sharpen|distort", true},
                                       {"enabled", "boolean", false},
                                       {"values", "numbers", false}};
constexpr ParamSpec kUpdateEffectParams[]{kSequence,
                                          {"clip", "id:clip", true},
                                          {"index", "integer", true},
                                          {"enabled", "boolean", false},
                                          {"values", "numbers", false}};
constexpr ParamSpec kRemoveEffectParams[]{
    kSequence, {"clip", "id:clip", true}, {"index", "integer", true}};
constexpr std::string_view kParamNames =
    "enum:positionX|positionY|scaleX|scaleY|rotation|anchorX|anchorY|opacity|cropLeft|"
    "cropRight|cropTop|cropBottom|gainDb|pan|temperature|tint|exposure|contrast|saturation";
constexpr ParamSpec kSetKeyframeParams[]{kSequence,
                                         {"clip", "id:clip", true},
                                         {"param", kParamNames, true},
                                         {"at", "time", true},
                                         {"value", "number", true},
                                         {"interpolation", "enum:hold|linear|bezier", false}};
constexpr ParamSpec kRemoveKeyframeParams[]{
    kSequence, {"clip", "id:clip", true}, {"param", kParamNames, true}, {"at", "time", true}};
constexpr ParamSpec kTrackAudioParams[]{kSequence,
                                        {"track", "id:track", true},
                                        {"muted", "boolean", false},
                                        {"soloed", "boolean", false},
                                        {"gainDb", "number", false},
                                        {"pan", "number", false}};
constexpr ParamSpec kTrackLockParams[]{
    kSequence, {"track", "id:track", true}, {"locked", "boolean", true}};
constexpr ParamSpec kRenameTrackParams[]{
    kSequence, {"track", "id:track", true}, {"name", "string", true}};
constexpr ParamSpec kTransitionRangeParams[]{kSequence,
                                             {"transition", "id:transition", true},
                                             {"start", "time", true},
                                             {"duration", "time", true}};
constexpr ParamSpec kTransitionKindParams[]{
    kSequence,
    {"transition", "id:transition", true},
    {"kind", "enum:crossDissolve|wipe|slide|iris|zoom|push|dipToBlack", true},
    {"direction", "enum:right|left|down|up", false}};

constexpr ParamSpec kRenderParams[]{kSequence,
                                    {"path", "string", true},
                                    {"start", "time", false},
                                    {"end", "time", false},
                                    {"audio", "boolean", false},
                                    {"copy", "boolean", false},
                                    {"videoCodec", "string", false},
                                    {"audioCodec", "string", false},
                                    {"bitRate", "integer", false},
                                    {"width", "integer", false},
                                    {"height", "integer", false},
                                    {"replace", "boolean", false},
                                    {"role", "string", false, v1_4},
                                    {"alpha", "boolean", false, v1_4},
                                    {"bitDepth", "integer", false, v1_5}};
constexpr ParamSpec kJobParams[]{{"job", "id:job", true}};
constexpr ParamSpec kRunActionParams[]{{"action", "string", true}};
constexpr ParamSpec kPlayheadParams[]{{"at", "time", true}};
constexpr ParamSpec kSelectParams[]{{"clips", "ids:clip", false}};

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
    Method{"tracks.setAudio", v1_1,
           "Mute, solo, or set the gain and pan of a track; what is not given stays.",
           kTrackAudioParams, "{}", false, tracksSetAudio},
    Method{"tracks.setLocked", v1_1, "Lock a track against edits, or unlock it.", kTrackLockParams,
           "{}", false, tracksSetLocked},
    Method{"tracks.rename", v1_1, "Name a track for what it holds.", kRenameTrackParams, "{}",
           false, tracksRename},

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
    Method{"clips.describe", v1_1,
           "Everything a clip is set to: its place, transform, blend mode, sound, effects and "
           "keyframes, the keyframes at their times on the timeline.",
           kClipParams, "clip", false, clipsDescribe},
    Method{"clips.setTransform", v1_1,
           "Move, scale, rotate or fade a clip's picture; what is not given stays.",
           kTransformParams, "{}", false, clipsSetTransform},
    Method{"clips.setBlendMode", v1_1, "How a clip's picture combines with what is under it.",
           kBlendParams, "{}", false, clipsSetBlendMode},
    Method{"clips.setAudio", v1_1, "A clip's gain in decibels and its pan from -1 to 1.",
           kClipAudioParams, "{}", false, clipsSetAudio},

    Method{"effects.add", v1_1,
           "Add an effect to the end of a clip's stack, with any values that differ from its "
           "defaults.",
           kAddEffectParams, "{index}", false, effectsAdd},
    Method{"effects.update", v1_1,
           "Switch an effect on or off, or change its values; it is named by its index in the "
           "stack.",
           kUpdateEffectParams, "{}", false, effectsUpdate},
    Method{"effects.remove", v1_1,
           "Remove an effect from a clip's stack; the ones after it move up one.",
           kRemoveEffectParams, "{}", false, effectsRemove},

    Method{"keyframes.set", v1_1,
           "Key a parameter of a clip at a time on the timeline inside the clip, replacing any "
           "keyframe already there.",
           kSetKeyframeParams, "{}", false, keyframesSet},
    Method{"keyframes.remove", v1_1, "Remove the keyframe of a parameter at a time.",
           kRemoveKeyframeParams, "{}", false, keyframesRemove},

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
    Method{"transitions.setRange", v1_1,
           "Where a transition starts and how long it lasts; it has to stay across its cut.",
           kTransitionRangeParams, "{}", false, transitionsSetRange},
    Method{"transitions.setKind", v1_1, "What kind of transition it is, and which way it moves.",
           kTransitionKindParams, "{}", false, transitionsSetKind},

    Method{"transaction.begin", v1_0,
           "Start gathering edits into one undo step. Transactions do not nest.", kNoParams, "{}",
           false, transactionBegin},
    Method{"transaction.commit", v1_0, "Keep the open transaction's edits.", kNoParams, "{}", false,
           transactionCommit},
    Method{"transaction.abort", v1_0, "Undo every edit made since the transaction began.",
           kNoParams, "{}", false, transactionAbort},

    Method{"render.start", v1_2,
           "Render a sequence, or the range from start to end of it, to a file. It runs as a job "
           "the script goes on while: render.progress and render.finished say how it goes. "
           "role renders one role's sound alone, a stem, alpha keeps the transparency, and "
           "bitDepth asks for bits a channel.",
           kRenderParams, "{job, frames}", false, renderStart},
    Method{"render.status", v1_2, "How a render job stands.", kJobParams,
           "{job, state, path, framesDone, framesTotal, elapsedSeconds, error}", false,
           renderStatus},
    Method{"render.cancel", v1_2,
           "Stop a render job. Nothing it wrote is left, and a file it would have replaced stays "
           "as it was.",
           kJobParams, "{}", false, renderCancel},

    Method{"actions.list", v1_2,
           "The editor's actions a script may run, and whether this session can run them.",
           kNoParams, "{actions: [{id, label, category}], runnable}", false, actionsList},
    Method{"actions.run", v1_2,
           "Run one of the editor's actions as its keystroke would: at the playhead, on the "
           "selection. What it would have shown in a message box comes back instead.",
           kRunActionParams, "{messages: [{title, text, warning}]}", false, actionsRun},

    Method{"editor.describe", v1_3,
           "Which sequence the editor shows, where its playhead is in that sequence's frames, and "
           "which clips are selected. Only in the editor.",
           kNoParams, "{sequence, playhead, selection: [clip]}", false, editorDescribe},
    Method{"editor.setPlayhead", v1_3,
           "Put the editor's playhead on a frame of the sequence it shows, where actions.run "
           "acts.",
           kPlayheadParams, "{sequence, playhead, selection}", false, editorSetPlayhead},
    Method{"editor.select", v1_3,
           "Select exactly these clips of the sequence the editor shows, the first as the one "
           "named first; none clears the selection.",
           kSelectParams, "{sequence, playhead, selection}", false, editorSelect},
};

/// A notification: sent to the script, never answered.
struct Notification {
    std::string_view name;
    ApiVersion since;
    std::string_view summary;
    /// Its parameters. Required means always there and never null.
    std::span<const ParamSpec> params;
};

constexpr ParamSpec kProgressParams[]{{"job", "id:job", true},
                                      {"framesDone", "integer", true},
                                      {"framesTotal", "integer", true},
                                      {"elapsedSeconds", "number", true}};
constexpr ParamSpec kFinishedParams[]{{"job", "id:job", true},
                                      {"state", "enum:done|failed|cancelled", true},
                                      {"path", "string", true},
                                      {"error", "error", false},
                                      {"framesEncoded", "integer", true},
                                      {"copied", "boolean", true},
                                      {"copyReason", "string", true},
                                      {"textLayersSkipped", "integer", true}};

const std::array kNotifications{
    Notification{"render.progress", v1_2,
                 "How far a render job has got. At most ten a second, and the first as soon as "
                 "it starts.",
                 kProgressParams},
    Notification{"render.finished", v1_2,
                 "A render job has ended. The last thing said about it; error is null unless it "
                 "failed, and then has a code and a message.",
                 kFinishedParams},
};

std::string versionText(ApiVersion version) {
    return std::to_string(version.major) + "." + std::to_string(version.minor);
}

Json describeParams(std::span<const ParamSpec> specs) {
    Json params = Json::array();
    for (const ParamSpec& param : specs) {
        Json described{{"name", std::string{param.name}},
                       {"type", std::string{param.type}},
                       {"required", param.required}};
        // Only where it differs from the method's: a parameter that came
        // later is one a script talking to an older editor cannot send.
        if (param.since.major > 0) {
            described["since"] = versionText(param.since);
        }
        params.push_back(std::move(described));
    }
    return params;
}

}  // namespace

void endTransaction(Context& context, bool keep) {
    const std::size_t start = *context.transactionStart;
    context.commands.endGroup();
    context.commands.breakMerge();
    context.transactionStart.reset();
    if (keep) {
        return;
    }
    // Back to where it began. The group made one step of it, but undoing to a
    // position rather than once means abort cannot be wrong about that.
    while (context.commands.position() > start && context.commands.undo(context.project)) {
        ++context.edits;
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
        out.push_back(Json{{"name", std::string{method.name}},
                           {"since", versionText(method.since)},
                           {"stable", !method.name.starts_with("experimental.")},
                           {"summary", std::string{method.summary}},
                           {"params", describeParams(method.params)},
                           {"returns", std::string{method.returns}},
                           {"needsProjectFile", method.needsFile}});
    }
    return out;
}

Json describeNotifications() {
    Json out = Json::array();
    for (const Notification& each : kNotifications) {
        out.push_back(Json{{"name", std::string{each.name}},
                           {"since", versionText(each.since)},
                           {"summary", std::string{each.summary}},
                           {"params", describeParams(each.params)}});
    }
    return out;
}

Json describeActions() {
    Json out = Json::array();
    for (const ui::ActionInfo& action : ui::allActions()) {
        if (action.scriptable) {
            out.push_back(std::string{action.id});
        }
    }
    return out;
}

}  // namespace zaro::script::detail
