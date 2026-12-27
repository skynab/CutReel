#include "zaro/core/io/Edl.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "zaro/core/time/Timecode.h"

#include "PathUrl.h"

namespace zaro::io {
namespace {

// --- Channels ---------------------------------------------------------------

/// The tracks an event lands on, as bits: a list names them together, and an
/// event for a picture with its sound is one event, not two.
constexpr unsigned kPicture = 1u;
constexpr unsigned kSound1 = 2u;
constexpr unsigned kSound2 = 4u;
constexpr unsigned kSound3 = 8u;
constexpr unsigned kSound4 = 16u;
constexpr int kSoundTracks = 4;

/// The channel field for a set of tracks, or empty when the format has no
/// name for that combination -- picture with only the second sound track, say
/// -- and the events have to be written apart.
std::string channelName(unsigned channels) {
    switch (channels) {
        case kPicture:
            return "V";
        case kSound1:
            return "A";
        case kSound2:
            return "A2";
        case kPicture | kSound1:
            return "B";
        case kSound1 | kSound2:
            return "AA";
        case kPicture | kSound1 | kSound2:
            return "AA/V";
        default:
            return {};
    }
}

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

/// The mirror of `channelName`, wider: `A3` and `A4` are read, as are the
/// slash-joined spellings other programs write. Zero for anything else, so an
/// event for a channel nothing here has is skipped rather than guessed at.
unsigned channelsNamed(const std::string& field) {
    const std::string name = upper(field);
    if (name == "B") {
        return kPicture | kSound1;
    }
    unsigned out = 0;
    std::size_t begin = 0;
    while (begin <= name.size()) {
        const std::size_t slash = name.find('/', begin);
        const std::string part =
            name.substr(begin, slash == std::string::npos ? std::string::npos : slash - begin);
        if (part == "V") {
            out |= kPicture;
        } else if (part == "A" || part == "A1") {
            out |= kSound1;
        } else if (part == "A2") {
            out |= kSound2;
        } else if (part == "A3") {
            out |= kSound3;
        } else if (part == "A4") {
            out |= kSound4;
        } else if (part == "AA") {
            out |= kSound1 | kSound2;
        } else {
            return 0;
        }
        if (slash == std::string::npos) {
            break;
        }
        begin = slash + 1;
    }
    return out;
}

// --- Writing ----------------------------------------------------------------

/// One event as it will be written: a shot, on one or more channels, and the
/// dissolve that brings it in, if one does.
struct Shot {
    unsigned channels{0};
    /// Sequence frames, before the start timecode is added.
    std::int64_t recordIn{0};
    std::int64_t recordOut{0};
    /// Source frames, counted at the sequence's rate from the file's first.
    std::int64_t sourceIn{0};
    std::int64_t sourceOut{0};
    const model::MediaRef* media{nullptr};
    std::string name;
    model::LinkId link;

    bool dissolve{false};
    bool wipe{false};
    std::int64_t dissolveFrames{0};
    /// Where the outgoing shot is in its own source when the blend starts.
    std::int64_t outgoingSource{0};
    std::string outgoingName;
    /// What only this program says about the dissolve, or empty.
    std::string zaro;

    /// Whether `other` is this same event on more channels: picture and its
    /// linked sound, cut at the same frames from the same file.
    [[nodiscard]] bool sameEventAs(const Shot& other) const {
        return link.isValid() && link == other.link && media == other.media &&
               recordIn == other.recordIn && recordOut == other.recordOut &&
               sourceIn == other.sourceIn && sourceOut == other.sourceOut &&
               dissolve == other.dissolve && wipe == other.wipe &&
               dissolveFrames == other.dissolveFrames && outgoingSource == other.outgoingSource &&
               zaro == other.zaro;
    }
};

/// The file a clip reads, or none when it is not a clip a list can name.
const model::MediaRef* mediaOf(const model::Project& project, const model::Clip& clip) {
    if (!clip.enabled || clip.graphic.isSet() || clip.nested.isValid() || clip.adjustment ||
        clip.timelineRange.isEmpty()) {
        return nullptr;
    }
    return project.findMedia(clip.activeSource());
}

/// Where in its source a clip is at `at`, in frames of the sequence's rate.
///
/// Forwards even for a reversed clip: a list would need an `M2` line with a
/// negative speed to say otherwise, and that is the line `Edl.h` says is not
/// read back. So a reversed clip arrives elsewhere playing forwards over the
/// right frames, which is the shape of the cut if not its direction.
std::int64_t sourceFrameAt(const model::Clip& clip, const time::RationalTime& at,
                           const time::Rational& rate) {
    if (!clip.reversed) {
        return std::max<std::int64_t>(0, clip.activeBaseSourceTimeAt(at, rate).frames());
    }
    model::Clip forwards = clip;
    forwards.reversed = false;
    return std::max<std::int64_t>(0, forwards.activeBaseSourceTimeAt(at, rate).frames());
}

std::string oneLine(std::string text) {
    std::replace(text.begin(), text.end(), '\r', ' ');
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

std::string decimal(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%g", value);
    return buffer;
}

/// What this program knows about a dissolve that a list has no field for.
std::string zaroOf(const model::Transition& span, std::int64_t cutFrames) {
    std::string out;
    const auto add = [&out](const std::string& field) {
        if (!out.empty()) {
            out += ' ';
        }
        out += field;
    };
    if (span.kind != model::TransitionKind::CrossDissolve) {
        add(std::string{"kind="} + model::toString(span.kind));
    }
    if (model::transitionTravels(span.kind)) {
        add(std::string{"direction="} + model::toString(span.direction));
    }
    if (span.easing != model::TransitionEasing::Linear) {
        add(std::string{"easing="} + model::toString(span.easing));
    }
    if (model::transitionHasEdge(span.kind) && span.softness > 0.0) {
        add("softness=" + decimal(span.softness));
    }
    if (cutFrames > 0) {
        add("cut=" + std::to_string(cutFrames));
    }
    return out;
}

/// The writable clips of one track, as shots on one channel.
void collectShots(const model::Project& project, const model::Track& track, unsigned channel,
                  const time::Rational& rate, std::vector<Shot>& out) {
    const auto frames = [&rate](const time::RationalTime& t) {
        return t.rescaledTo(rate).frames();
    };
    for (const model::Clip& clip : track.clips()) {
        const model::MediaRef* media = mediaOf(project, clip);
        if (media == nullptr) {
            continue;
        }
        // Only a join between two clips the list names. A span from a title,
        // say, has no outgoing event to dissolve from, and is written as the
        // cut it is underneath.
        const model::Transition* into = nullptr;
        const model::Transition* outOf = nullptr;
        for (const model::Transition& span : track.transitions()) {
            if (!span.isCrossFade()) {
                continue;
            }
            if (span.to == clip.id) {
                const model::Clip* from = track.find(span.from);
                if (from != nullptr && mediaOf(project, *from) != nullptr) {
                    into = &span;
                }
            }
            if (span.from == clip.id) {
                const model::Clip* to = track.find(span.to);
                if (to != nullptr && mediaOf(project, *to) != nullptr) {
                    outOf = &span;
                }
            }
        }

        Shot shot;
        shot.channels = channel;
        shot.media = media;
        shot.name = oneLine(clip.name.empty() ? media->name : clip.name);
        shot.link = clip.link;
        const time::RationalTime in = into != nullptr ? into->range.start() : clip.start();
        const time::RationalTime outAt =
            outOf != nullptr ? outOf->range.start() : clip.endExclusive();
        shot.recordIn = frames(in);
        shot.recordOut = std::max(shot.recordIn, frames(outAt));
        shot.sourceIn = sourceFrameAt(clip, in, rate);
        shot.sourceOut = sourceFrameAt(clip, outAt, rate);

        if (into != nullptr) {
            const model::Clip& from = *track.find(into->from);
            shot.dissolve = true;
            shot.wipe = into->kind == model::TransitionKind::Wipe;
            shot.dissolveFrames = frames(into->range.duration());
            shot.outgoingSource = sourceFrameAt(from, into->range.start(), rate);
            shot.outgoingName =
                oneLine(from.name.empty() ? mediaOf(project, from)->name : from.name);
            shot.zaro = zaroOf(*into, frames(clip.start()) - shot.recordIn);
        }
        out.push_back(std::move(shot));
    }
}

/// `text` padded with spaces to `width`, for the columns a list is read in.
std::string padded(std::string text, std::size_t width) {
    if (text.size() < width) {
        text.append(width - text.size(), ' ');
    }
    return text;
}

std::string timecode(std::int64_t frames, const time::Rational& rate) {
    return time::timecodeFromFrames(frames, rate, false).toString();
}

std::string numbered(std::int64_t value, std::size_t digits) {
    std::string text = std::to_string(value);
    if (text.size() < digits) {
        text.insert(0, digits - text.size(), '0');
    }
    return text;
}

/// One event line, in the columns CMX 3600 lays out: number, reel, channel,
/// transition and its length, then source in and out and record in and out.
std::string eventLine(std::int64_t number, const std::string& channel,
                      const std::string& transition, std::optional<std::int64_t> length,
                      std::int64_t sourceIn, std::int64_t sourceOut, std::int64_t recordIn,
                      std::int64_t recordOut, const time::Rational& rate) {
    // `AX` is the reel name for a file rather than a tape: there is no reel,
    // and the comments under the event say which file it is.
    return numbered(number, 3) + "  " + padded("AX", 8) + " " + padded(channel, 5) + " " +
           padded(transition, 4) + " " +
           (length.has_value() ? numbered(*length, 3) : std::string(3, ' ')) + " " +
           timecode(sourceIn, rate) + " " + timecode(sourceOut, rate) + " " +
           timecode(recordIn, rate) + " " + timecode(recordOut, rate);
}

// --- Reading ----------------------------------------------------------------

/// `key=value` pairs from a `* ZARO:` comment.
std::map<std::string, std::string> zaroFields(std::string_view text) {
    std::map<std::string, std::string> out;
    std::istringstream words{std::string{text}};
    std::string word;
    while (words >> word) {
        const std::size_t equals = word.find('=');
        if (equals != std::string::npos && equals > 0) {
            out.emplace(word.substr(0, equals), word.substr(equals + 1));
        }
    }
    return out;
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> out;
    std::string line;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r' || c == '\n') {
            out.push_back(std::move(line));
            line.clear();
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
        } else {
            line += c;
        }
    }
    if (!line.empty()) {
        out.push_back(std::move(line));
    }
    return out;
}

std::string trimmed(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string{text.substr(begin, end - begin)};
}

/// What follows `prefix` on a comment line, case ignored, or nothing.
std::optional<std::string> afterPrefix(const std::string& line, std::string_view prefix) {
    if (line.size() < prefix.size()) {
        return std::nullopt;
    }
    if (upper(line.substr(0, prefix.size())) != prefix) {
        return std::nullopt;
    }
    return trimmed(std::string_view{line}.substr(prefix.size()));
}

bool allDigits(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c)) != 0;
    });
}

/// Whether a line is an event's, whatever rate its timecodes are at: a number
/// first, and room for a reel, a channel, a transition and four timecodes.
bool looksLikeEvent(const std::string& line) {
    std::istringstream words{line};
    std::string first;
    words >> first;
    std::size_t count = first.empty() ? 0 : 1;
    std::string word;
    while (words >> word) {
        ++count;
    }
    return count >= 8 && allDigits(first);
}

/// The text of a comment line, after its `*`, or nothing for any other line.
/// Some programs write a space after the star and some do not.
std::optional<std::string> commentOf(const std::string& line) {
    if (line.empty() || line.front() != '*') {
        return std::nullopt;
    }
    return trimmed(std::string_view{line}.substr(1));
}

/// One event line, read.
struct EventLine {
    std::int64_t number{0};
    std::string reel;
    unsigned channels{0};
    /// `C`, `D`, `W` or `K`: a cut, a dissolve, a wipe or a key.
    char kind{'C'};
    std::int64_t length{0};
    std::int64_t sourceIn{0};
    std::int64_t sourceOut{0};
    std::int64_t recordIn{0};
    std::int64_t recordOut{0};
};

/// A timecode field as a frame count at `rate`, drop frame when the list says
/// so or the label does.
std::optional<std::int64_t> framesOf(const std::string& field, const time::Rational& rate,
                                     bool dropFrame) {
    auto parsed = time::parseTimecode(field);
    if (!parsed || parsed->negative) {
        return std::nullopt;
    }
    parsed->dropFrame = (parsed->dropFrame || dropFrame) && time::supportsDropFrame(rate);
    return time::framesFromTimecode(*parsed, rate);
}

/// An event line, or nothing for any other line: a comment, a title, an `M2`,
/// or something this reader does not know, which a list from another program
/// may well have.
///
/// Read from the right. The four timecodes are always last, and the fields
/// before them are found from there, so a reel name is whatever is left -- a
/// list from a file-based program can have one far wider than eight letters.
std::optional<EventLine> readEventLine(const std::string& line, const time::Rational& rate,
                                       bool dropFrame) {
    std::istringstream words{line};
    std::vector<std::string> fields;
    std::string word;
    while (words >> word) {
        fields.push_back(word);
    }
    if (fields.size() < 8 || !allDigits(fields[0])) {
        return std::nullopt;
    }
    const std::size_t times = fields.size() - 4;
    EventLine out;
    const auto sourceIn = framesOf(fields[times], rate, dropFrame);
    const auto sourceOut = framesOf(fields[times + 1], rate, dropFrame);
    const auto recordIn = framesOf(fields[times + 2], rate, dropFrame);
    const auto recordOut = framesOf(fields[times + 3], rate, dropFrame);
    if (!sourceIn || !sourceOut || !recordIn || !recordOut) {
        return std::nullopt;
    }
    out.sourceIn = *sourceIn;
    out.sourceOut = *sourceOut;
    out.recordIn = *recordIn;
    out.recordOut = *recordOut;

    std::size_t at = times - 1;
    const auto isTransition = [](const std::string& field) {
        const char first = static_cast<char>(std::toupper(static_cast<unsigned char>(field[0])));
        return first == 'C' || first == 'D' || first == 'W' || first == 'K';
    };
    if (allDigits(fields[at]) && at >= 3 && isTransition(fields[at - 1])) {
        out.length = std::strtoll(fields[at].c_str(), nullptr, 10);
        --at;
    }
    if (at < 3 || !isTransition(fields[at])) {
        return std::nullopt;
    }
    out.kind = static_cast<char>(std::toupper(static_cast<unsigned char>(fields[at][0])));
    out.channels = channelsNamed(fields[at - 1]);
    for (std::size_t i = 1; i + 1 < at; ++i) {
        if (!out.reel.empty()) {
            out.reel += ' ';
        }
        out.reel += fields[i];
    }
    out.number = std::strtoll(fields[0].c_str(), nullptr, 10);
    return out;
}

/// An event: the line that places a shot, and what the comments under it say.
struct Event {
    EventLine line;
    /// Whether a dissolve or a wipe brings this shot in, from the shot before
    /// it on the same channels.
    bool blended{false};
    std::string fromName;
    std::string toName;
    std::string sourceFile;
    std::map<std::string, std::string> zaro;
};

bool isBlack(const std::string& reel) {
    const std::string name = upper(reel);
    return name == "BL" || name == "BLK" || name == "BLACK";
}

/// A clip read from an event, on one track, before it is placed.
struct Placed {
    /// 0 for the picture, 1 to 4 for sound.
    int track{0};
    model::Clip clip;
    std::size_t event{0};
    bool inserted{false};
};

/// Move the start of `clip` later by `frames`, keeping its source in step.
void delayStart(model::Clip& clip, std::int64_t frames, const time::Rational& rate) {
    const std::int64_t timeline = clip.timelineRange.duration().frames();
    const std::int64_t source = clip.sourceRange.duration().frames();
    // Rounded to the nearest source frame, which is exact at normal speed and
    // the best a list's whole frames allow at any other.
    const std::int64_t sourceFrames =
        timeline > 0 ? (frames * source * 2 + timeline) / (2 * timeline) : frames;
    clip.timelineRange =
        time::TimeRange{clip.timelineRange.start() + time::RationalTime{frames, rate},
                        time::RationalTime{timeline - frames, rate}};
    clip.sourceRange =
        time::TimeRange{clip.sourceRange.start() +
                            time::RationalTime{sourceFrames, clip.sourceRange.start().rate()},
                        time::RationalTime{source - sourceFrames, clip.sourceRange.start().rate()}};
}

/// Move the end of `clip` later by `frames`, keeping its source in step.
void extendEnd(model::Clip& clip, std::int64_t frames, const time::Rational& rate) {
    const std::int64_t timeline = clip.timelineRange.duration().frames();
    const std::int64_t source = clip.sourceRange.duration().frames();
    const std::int64_t sourceFrames =
        timeline > 0 ? (frames * source * 2 + timeline) / (2 * timeline) : frames;
    clip.timelineRange =
        time::TimeRange{clip.timelineRange.start(), time::RationalTime{timeline + frames, rate}};
    clip.sourceRange =
        time::TimeRange{clip.sourceRange.start(),
                        time::RationalTime{source + sourceFrames, clip.sourceRange.start().rate()}};
}

}  // namespace

Result<std::string> writeEdl(const model::Project& project, model::SequenceId sequenceId,
                             model::TrackId video) {
    const model::Sequence* sequence = project.findSequence(sequenceId);
    if (sequence == nullptr) {
        return Error{ErrorCode::NotFound, "no such sequence"};
    }
    const model::Track* picture = nullptr;
    if (video.isValid()) {
        for (const model::Track& track : sequence->videoTracks()) {
            if (track.id() == video) {
                picture = &track;
            }
        }
        if (picture == nullptr) {
            return Error{ErrorCode::NotFound, "the sequence has no such picture track"};
        }
    } else if (!sequence->videoTracks().empty()) {
        picture = &sequence->videoTracks().front();
    }

    const time::Rational rate = sequence->frameRate();
    std::vector<Shot> shots;
    if (picture != nullptr) {
        collectShots(project, *picture, kPicture, rate, shots);
    }
    const std::vector<model::Track>& sound = sequence->audioTracks();
    if (!sound.empty()) {
        collectShots(project, sound[0], kSound1, rate, shots);
    }
    if (sound.size() > 1) {
        collectShots(project, sound[1], kSound2, rate, shots);
    }
    // In record order, the order a list is played in; the picture before its
    // sound at the same frame, which is the order the channels are named in.
    std::stable_sort(shots.begin(), shots.end(), [](const Shot& a, const Shot& b) {
        return a.recordIn != b.recordIn ? a.recordIn < b.recordIn : a.channels < b.channels;
    });

    // A picture and its linked sound, cut together, are one event on both
    // channels. Written apart they are two shots that happen to line up, and a
    // conform -- or this reader -- has no reason to keep them together.
    std::vector<bool> merged(shots.size(), false);
    for (std::size_t i = 0; i < shots.size(); ++i) {
        if (merged[i]) {
            continue;
        }
        for (std::size_t j = i + 1; j < shots.size() && shots[j].recordIn == shots[i].recordIn;
             ++j) {
            if (merged[j] || (shots[i].channels & shots[j].channels) != 0 ||
                !shots[i].sameEventAs(shots[j]) ||
                channelName(shots[i].channels | shots[j].channels).empty()) {
                continue;
            }
            shots[i].channels |= shots[j].channels;
            merged[j] = true;
        }
    }

    const std::int64_t start = sequence->startTime().rescaledTo(rate).frames();
    const std::string newline = "\r\n";
    std::string out;
    out += "TITLE: " + oneLine(sequence->name().empty() ? "Sequence" : sequence->name()) + newline;
    out += "FCM: NON-DROP FRAME" + newline;
    out += "* ZARO: rate=" + rate.toString() + " width=" + std::to_string(sequence->width()) +
           " height=" + std::to_string(sequence->height()) + " start=" + std::to_string(start) +
           newline;

    std::int64_t number = 0;
    for (std::size_t i = 0; i < shots.size(); ++i) {
        if (merged[i]) {
            continue;
        }
        const Shot& shot = shots[i];
        ++number;
        const std::string channel = channelName(shot.channels);
        out += newline;
        if (shot.dissolve) {
            // The outgoing shot, held where the blend starts; then the
            // incoming one, with the blend's length. Two lines, one number:
            // the format's spelling of a dissolve.
            out +=
                eventLine(number, channel, "C", std::nullopt, shot.outgoingSource,
                          shot.outgoingSource, start + shot.recordIn, start + shot.recordIn, rate) +
                newline;
            out += eventLine(number, channel, shot.wipe ? "W001" : "D", shot.dissolveFrames,
                             shot.sourceIn, shot.sourceOut, start + shot.recordIn,
                             start + shot.recordOut, rate) +
                   newline;
            out += "* FROM CLIP NAME: " + shot.outgoingName + newline;
            out += "* TO CLIP NAME: " + shot.name + newline;
        } else {
            out += eventLine(number, channel, "C", std::nullopt, shot.sourceIn, shot.sourceOut,
                             start + shot.recordIn, start + shot.recordOut, rate) +
                   newline;
            out += "* FROM CLIP NAME: " + shot.name + newline;
        }
        // The original, never the proxy, for the reason `writeFile` gives in
        // `PremiereXml.cpp`.
        out += "* SOURCE FILE: " + oneLine(shot.media->path) + newline;
        if (!shot.zaro.empty()) {
            out += "* ZARO: " + shot.zaro + newline;
        }
    }
    return out;
}

std::optional<EdlFormat> statedEdlFormat(const std::string& text) {
    for (const std::string& raw : linesOf(text)) {
        const std::string line = trimmed(raw);
        if (looksLikeEvent(line)) {
            // Only the header says it; a comment under an event is that
            // event's.
            break;
        }
        const auto comment = commentOf(line);
        const auto rest = comment ? afterPrefix(*comment, "ZARO:") : std::nullopt;
        if (!rest) {
            continue;
        }
        const auto fields = zaroFields(*rest);
        const auto rateField = fields.find("rate");
        if (rateField == fields.end()) {
            continue;
        }
        const auto rate = time::Rational::parse(rateField->second);
        if (!rate || !rate->isPositive()) {
            continue;
        }
        EdlFormat out;
        out.rate = *rate;
        if (const auto width = fields.find("width"); width != fields.end()) {
            out.width = static_cast<std::int32_t>(std::strtol(width->second.c_str(), nullptr, 10));
        }
        if (const auto height = fields.find("height"); height != fields.end()) {
            out.height =
                static_cast<std::int32_t>(std::strtol(height->second.c_str(), nullptr, 10));
        }
        return out;
    }
    return std::nullopt;
}

Result<model::Project> readEdl(const std::string& text, const EdlFormat& format) {
    const time::Rational rate = format.rate;
    if (!rate.isPositive()) {
        return Error{ErrorCode::InvalidData, "a list has to be read at a frame rate"};
    }

    std::string title;
    bool dropFrame = false;
    std::optional<std::int64_t> statedStart;
    std::vector<Event> events;
    for (const std::string& raw : linesOf(text)) {
        const std::string line = trimmed(raw);
        if (line.empty()) {
            continue;
        }
        if (const auto rest = afterPrefix(line, "TITLE:")) {
            title = *rest;
            continue;
        }
        if (const auto rest = afterPrefix(line, "FCM:")) {
            // A list may change its mind between events, and the label count
            // changes with it.
            const std::string mode = upper(*rest);
            dropFrame =
                mode.find("NON") == std::string::npos && mode.find("DROP") != std::string::npos;
            continue;
        }
        if (const auto comment = commentOf(line)) {
            if (events.empty()) {
                if (const auto rest = afterPrefix(*comment, "ZARO:")) {
                    const auto fields = zaroFields(*rest);
                    if (const auto found = fields.find("start"); found != fields.end()) {
                        statedStart = std::strtoll(found->second.c_str(), nullptr, 10);
                    }
                }
                continue;
            }
            Event& event = events.back();
            if (const auto from = afterPrefix(*comment, "FROM CLIP NAME:")) {
                event.fromName = *from;
            } else if (const auto to = afterPrefix(*comment, "TO CLIP NAME:")) {
                event.toName = *to;
            } else if (const auto file = afterPrefix(*comment, "SOURCE FILE:")) {
                event.sourceFile = *file;
            } else if (const auto zaro = afterPrefix(*comment, "ZARO:")) {
                event.zaro = zaroFields(*zaro);
            }
            continue;
        }
        auto read = readEventLine(line, rate, dropFrame);
        if (!read) {
            continue;
        }
        // The first line of a dissolve holds the outgoing shot still for no
        // frames at all, so it places nothing, as an event of no length never
        // does. The shot it names is the event before; the second line, under
        // the same number, is the one that brings the next shot in.
        Event event;
        event.line = *read;
        event.blended = (read->kind == 'D' || read->kind == 'W') && read->length > 0;
        events.push_back(std::move(event));
    }

    model::Project project;
    model::Sequence sequence{project.ids().next<model::SequenceTag>(),
                             title.empty() ? std::string{"Sequence"} : title, rate};
    if (format.width > 0 && format.height > 0) {
        sequence.setSize(format.width, format.height);
    }

    // Where the record starts. Said outright by a list this program wrote;
    // otherwise the hour the first event falls in, which is where a list that
    // starts at 01:00:00:00 -- most of them -- means its sequence to begin.
    std::int64_t start = 0;
    if (statedStart.has_value()) {
        start = std::max<std::int64_t>(0, *statedStart);
    } else {
        std::optional<std::int64_t> first;
        for (const Event& event : events) {
            if (!isBlack(event.line.reel) && event.line.channels != 0 &&
                event.line.recordOut > event.line.recordIn) {
                first =
                    first.has_value() ? std::min(*first, event.line.recordIn) : event.line.recordIn;
            }
        }
        if (first.has_value()) {
            time::Timecode hour = time::timecodeFromFrames(*first, rate, dropFrame);
            hour.minutes = 0;
            hour.seconds = 0;
            hour.frames = 0;
            start = time::framesFromTimecode(hour, rate).value_or(0);
        }
    }
    sequence.setStartTime(time::RationalTime{start, rate});

    // One file per path, as `PremiereXml.cpp` keys them. A list from a tape
    // workflow names no file at all, only a reel and perhaps a clip name;
    // either becomes the path, which is what relinking looks for beside the
    // list.
    std::map<std::string, model::MediaRefId> files;
    std::vector<Placed> placed;
    int soundTracks = 0;
    bool anyPicture = false;
    for (std::size_t index = 0; index < events.size(); ++index) {
        const Event& event = events[index];
        const EventLine& line = event.line;
        if (isBlack(line.reel) || line.channels == 0 || line.recordOut <= line.recordIn ||
            line.recordIn < start) {
            continue;
        }
        const std::string name =
            event.blended && !event.toName.empty() ? event.toName : event.fromName;
        std::string path = event.sourceFile;
        if (path.empty()) {
            path = name.empty() ? line.reel : name;
        }
        model::MediaRefId media;
        if (const auto found = files.find(path); found != files.end()) {
            media = found->second;
        } else {
            model::MediaRef ref;
            ref.id = project.ids().next<model::MediaRefTag>();
            ref.path = path;
            ref.name = event.sourceFile.empty() ? path : fileNameOf(path);
            ref.info.path = path;
            media = project.addMedia(std::move(ref));
            files.emplace(path, media);
        }

        const std::int64_t recordFrames = line.recordOut - line.recordIn;
        const std::int64_t sourceFrames =
            line.sourceOut > line.sourceIn ? line.sourceOut - line.sourceIn : recordFrames;
        model::Clip clip;
        clip.source = media;
        clip.name = name.empty() ? fileNameOf(path) : name;
        clip.sourceRange = time::TimeRange{time::RationalTime{line.sourceIn, rate},
                                           time::RationalTime{sourceFrames, rate}};
        clip.timelineRange = time::TimeRange{time::RationalTime{line.recordIn - start, rate},
                                             time::RationalTime{recordFrames, rate}};

        std::vector<int> tracks;
        if ((line.channels & kPicture) != 0) {
            tracks.push_back(0);
            anyPicture = true;
        }
        for (int sound = 1; sound <= kSoundTracks; ++sound) {
            if ((line.channels & (kSound1 << (sound - 1))) != 0) {
                tracks.push_back(sound);
                soundTracks = std::max(soundTracks, sound);
            }
        }
        // One event on several channels is one shot, picture and sound
        // together, and moves together here.
        const model::LinkId link =
            tracks.size() > 1 ? project.ids().next<model::LinkTag>() : model::LinkId{};
        for (const int track : tracks) {
            Placed one;
            one.track = track;
            one.clip = clip;
            one.clip.id = project.ids().next<model::ClipTag>();
            one.clip.link = link;
            one.event = index;
            placed.push_back(std::move(one));
        }
    }
    if (placed.empty()) {
        return Error{ErrorCode::InvalidData, "the list holds no events this program can place"};
    }

    // The blends, now that every shot is known: each joins its shot to the one
    // that ends where it starts, on the same track. Where this program wrote
    // the list, the cut it moved to the start of the blend goes back.
    struct Blend {
        int track{0};
        std::size_t from{0};
        std::size_t to{0};
        time::TimeRange range;
        const Event* event{nullptr};
    };
    std::vector<Blend> blends;
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const Event& event = events[placed[i].event];
        if (!event.blended || event.line.length <= 0) {
            continue;
        }
        const time::RationalTime at = placed[i].clip.start();
        std::optional<std::size_t> outgoing;
        for (std::size_t j = 0; j < placed.size(); ++j) {
            if (j != i && placed[j].track == placed[i].track &&
                placed[j].clip.endExclusive() == at) {
                outgoing = j;
            }
        }
        if (!outgoing.has_value()) {
            // A dissolve from black, or from a shot this reader skipped: the
            // cut is still a cut.
            continue;
        }
        const time::TimeRange range{at, time::RationalTime{event.line.length, rate}};
        if (const auto found = event.zaro.find("cut"); found != event.zaro.end()) {
            const std::int64_t cut = std::strtoll(found->second.c_str(), nullptr, 10);
            if (cut > 0 && cut <= event.line.length &&
                cut < placed[i].clip.timelineRange.duration().frames()) {
                extendEnd(placed[*outgoing].clip, cut, rate);
                delayStart(placed[i].clip, cut, rate);
            }
        }
        blends.push_back(Blend{placed[i].track, *outgoing, i, range, &event});
    }

    // Tracks only for the channels the list used, numbered as it numbered
    // them: a list on A2 alone still puts its sound on the second track.
    std::vector<model::TrackId> trackIds(static_cast<std::size_t>(kSoundTracks + 1));
    if (anyPicture) {
        trackIds[0] = project.ids().next<model::TrackTag>();
        sequence.addTrack(trackIds[0], model::TrackKind::Video, "V1");
    }
    for (int sound = 1; sound <= soundTracks; ++sound) {
        const auto id = project.ids().next<model::TrackTag>();
        trackIds[static_cast<std::size_t>(sound)] = id;
        sequence.addTrack(id, model::TrackKind::Audio, "A" + std::to_string(sound));
    }
    for (Placed& one : placed) {
        model::Track* track = sequence.findTrack(trackIds[static_cast<std::size_t>(one.track)]);
        // Two events over the same frames of one channel: a hand-edited list,
        // or a program's off-by-one. The first wins, as `PremiereXml.cpp`
        // keeps the first of two overlapping items.
        if (track == nullptr || !track->isRangeFree(one.clip.timelineRange)) {
            continue;
        }
        track->insert(one.clip);
        one.inserted = true;
    }

    std::map<int, std::vector<model::Transition>> spans;
    for (const Blend& blend : blends) {
        if (!placed[blend.from].inserted || !placed[blend.to].inserted) {
            continue;
        }
        model::Transition span;
        span.id = project.ids().next<model::TransitionTag>();
        span.from = placed[blend.from].clip.id;
        span.to = placed[blend.to].clip.id;
        span.range = blend.range;
        span.kind = blend.event->line.kind == 'W' ? model::TransitionKind::Wipe
                                                  : model::TransitionKind::CrossDissolve;
        const auto& zaro = blend.event->zaro;
        if (const auto found = zaro.find("kind"); found != zaro.end()) {
            span.kind = model::transitionKindFromString(found->second.c_str());
        }
        if (const auto found = zaro.find("direction"); found != zaro.end()) {
            model::TransitionDirection direction{};
            if (model::transitionDirectionFromString(found->second.c_str(), direction)) {
                span.direction = direction;
            }
        }
        if (const auto found = zaro.find("easing"); found != zaro.end()) {
            span.easing = model::transitionEasingFromString(found->second.c_str());
        }
        if (const auto found = zaro.find("softness"); found != zaro.end()) {
            span.softness = std::clamp(std::strtod(found->second.c_str(), nullptr), 0.0, 1.0);
        }
        spans[blend.track].push_back(span);
    }
    for (auto& [track, list] : spans) {
        sequence.findTrack(trackIds[static_cast<std::size_t>(track)])
            ->setTransitions(std::move(list));
    }

    project.addSequence(std::move(sequence));
    return project;
}

Status saveEdl(const model::Project& project, model::SequenceId sequence, const std::string& path,
               model::TrackId video) {
    auto text = writeEdl(project, sequence, video);
    if (!text) {
        return text.error();
    }
    std::ofstream file{path, std::ios::binary};
    if (!file) {
        return Error{ErrorCode::Io, "cannot write " + path};
    }
    file.write(text->data(), static_cast<std::streamsize>(text->size()));
    if (!file) {
        return Error{ErrorCode::Io, "cannot write " + path};
    }
    return {};
}

Result<std::string> loadEdlText(const std::string& path) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        return Error{ErrorCode::NotFound, "cannot open " + path};
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

}  // namespace zaro::io
