#include <algorithm>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <set>

#include "zaro/core/media/Decoder.h"
#include "zaro/core/render/ColorPipeline.h"
#include "zaro/core/render/Resample.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

#include "Ffi.h"

namespace zaro::platform::ffmpeg {

struct ProjectMediaSource::State {
    struct VideoEntry {
        std::unique_ptr<media::VideoDecoder> decoder;
    };

    /// The frames handed out by sourceFrameFor, kept alive until the next call
    /// for the same media.
    ///
    /// Also a memo. Asking the decoder for a time it has already passed forces
    /// a seek and a decode forward from the keyframe before it, so a second
    /// request for the frame already on screen is one of the most expensive
    /// things that can be asked of it -- and the monitor asks constantly: a
    /// resize, an overlay moving, any edit that repaints without moving the
    /// playhead. Remembering which frame this is turns all of those back into
    /// nothing.
    ///
    /// One slot per media rather than one slot in total, because the
    /// compositor visits every track before it comes back to the first. A
    /// single slot remembers whichever track drew last, so with two tracks on
    /// screen every request missed and every repaint of a stationary playhead
    /// cost two seeks -- measured at 1080p, a repeated composite went from
    /// 2.8ms to 19ms the moment a second video track existed. The memo has to
    /// span a whole composite to be a memo at all.
    ///
    /// Bounded, because each slot holds a decoded frame -- 33 MB of one at 4K
    /// -- and a long edit touches far more media than it ever shows at once.
    /// Least recently used goes first, and the capacity is well past the
    /// number of video tracks anybody stacks at one instant.
    struct SourceMemo {
        std::uint64_t media{0};
        time::RationalTime at{};
        media::VideoFrame frame;
    };
    /// Most recently used at the front. A list rather than a vector: the
    /// pointer handed back has to survive the next lookup reordering these.
    std::list<SourceMemo> sourceMemos;
    static constexpr std::size_t kMaxSourceMemos = 8;

    /// The memo for `media` at `at`, moved to the front, or null.
    [[nodiscard]] media::VideoFrame* findSourceMemo(std::uint64_t media,
                                                    const time::RationalTime& at) {
        for (auto it = sourceMemos.begin(); it != sourceMemos.end(); ++it) {
            if (it->media == media) {
                sourceMemos.splice(sourceMemos.begin(), sourceMemos, it);
                // Kept even when the time is wrong: the slot belongs to this
                // media either way, and the next store overwrites it in place.
                return it->at == at ? &it->frame : nullptr;
            }
        }
        return nullptr;
    }

    /// Take ownership of a frame and hand back where it now lives.
    media::VideoFrame* storeSourceMemo(std::uint64_t media, const time::RationalTime& at,
                                       media::VideoFrame frame) {
        for (auto it = sourceMemos.begin(); it != sourceMemos.end(); ++it) {
            if (it->media == media) {
                it->at = at;
                it->frame = std::move(frame);
                sourceMemos.splice(sourceMemos.begin(), sourceMemos, it);
                return &sourceMemos.front().frame;
            }
        }
        sourceMemos.push_front(SourceMemo{media, at, std::move(frame)});
        if (sourceMemos.size() > kMaxSourceMemos) {
            sourceMemos.pop_back();
        }
        return &sourceMemos.front().frame;
    }

    struct AudioEntry {
        std::unique_ptr<media::AudioDecoder> decoder;
        media::AudioBuffer pending;     ///< Decoded but not yet handed out.
        std::int64_t pendingOffset{0};  ///< How much of `pending` is consumed.
        std::int64_t position{-1};      ///< Next sample this decoder will produce.
    };

    std::map<std::uint64_t, std::string> paths;
    struct Size {
        std::int32_t width{0};
        std::int32_t height{0};
    };
    /// The picture size of the clip each proxy being read stands in for, from
    /// the project's probe of the original. A proxy has fewer pixels than its
    /// original and the same picture, so everything downstream is handed the
    /// original's size: the GPU's frame told it, the CPU's image resized to
    /// it. Without this a 960-wide proxy of 1080p filled half the frame.
    ///
    /// The picture's size, not the storage's: a proxy of anamorphic footage
    /// is drawn the shape the footage is seen at.
    std::map<std::uint64_t, Size> standInSizes;

    /// Tell a frame of a stand-in the size it stands for. Every other frame
    /// already knows its own, from its pixel aspect.
    void markDisplaySize(std::uint64_t media, media::VideoFrame& frame) const {
        if (const auto standIn = standInSizes.find(media); standIn != standInSizes.end()) {
            frame.setDisplaySize(standIn->second.width, standIn->second.height);
        }
    }
    /// Set only where somebody has told us the container is wrong.
    std::map<std::uint64_t, media::TransferFunction> overrides;
    std::map<std::uint64_t, media::ColorPrimaries> gamutOverrides;
    std::map<std::uint64_t, VideoEntry> video;
    std::map<std::uint64_t, AudioEntry> audio;
    /// Which media are single pictures, taken from the project once.
    std::set<std::uint64_t> stills;
    render::FrameCache cache;

    explicit State(std::size_t budget) : cache{budget} {}
};

ProjectMediaSource::ProjectMediaSource() = default;
ProjectMediaSource::~ProjectMediaSource() = default;

Result<std::unique_ptr<ProjectMediaSource>> ProjectMediaSource::open(const model::Project& project,
                                                                     std::size_t cacheBudgetBytes) {
    auto source = std::unique_ptr<ProjectMediaSource>(new ProjectMediaSource());
    source->state_ = std::make_unique<State>(cacheBudgetBytes);
    for (const model::MediaRef& ref : project.media()) {
        // Resolved once, here. A source that decided per read would have to be
        // told when the toggle moved, and the decoders it already opened would
        // still be on the old files.
        const std::string& resolved = project.resolvedPath(ref);
        source->state_->paths[ref.id.value()] = resolved;
        if (const media::VideoStreamInfo* video = ref.info.primaryVideo();
            resolved != ref.path && video != nullptr && video->width > 0 && video->height > 0) {
            source->state_->standInSizes[ref.id.value()] = {video->displayWidth(),
                                                            video->displayHeight()};
        }
        if (ref.info.isStill()) {
            source->state_->stills.insert(ref.id.value());
        }
        if (ref.transferOverride != media::TransferFunction::Unknown) {
            source->state_->overrides[ref.id.value()] = ref.transferOverride;
        }
        if (ref.primariesOverride != media::ColorPrimaries::Unknown) {
            source->state_->gamutOverrides[ref.id.value()] = ref.primariesOverride;
        }
    }
    return source;
}

const render::FrameCache& ProjectMediaSource::cache() const {
    return state_->cache;
}

/// Correct what the container claimed, before anything reads it.
///
/// Both read paths go through here, because the CPU converts to the working
/// space inside this class and the GPU converts in a shader from the frame's
/// own tag -- so a correction applied to one and not the other would show up
/// only in the export.
void ProjectMediaSource::applyOverride(model::MediaRefId media, media::VideoFrame& frame) const {
    const auto found = state_->overrides.find(media.value());
    const auto gamut = state_->gamutOverrides.find(media.value());
    if (found == state_->overrides.end() && gamut == state_->gamutOverrides.end()) {
        return;
    }
    media::ColorInfo color = frame.color();
    if (found != state_->overrides.end()) {
        color.transfer = found->second;
    }
    if (gamut != state_->gamutOverrides.end()) {
        color.primaries = gamut->second;
    }
    frame.setColor(color);
}

Result<const render::RgbaImage*> ProjectMediaSource::imageFor(
    model::MediaRefId media, const time::RationalTime& sourceTime) {
    // A still is the same picture at every instant, so it is cached under one
    // key rather than one per frame. Without this a photograph held for ten
    // seconds would fill the whole cache budget with identical copies of itself
    // and evict the footage around it.
    const time::RationalTime at = state_->stills.count(media.value()) != 0
                                      ? time::RationalTime{0, sourceTime.rate()}
                                      : sourceTime;
    if (const render::RgbaImage* cached = state_->cache.find(media, at)) {
        return cached;
    }

    const auto path = state_->paths.find(media.value());
    if (path == state_->paths.end()) {
        return Error{ErrorCode::NotFound, "this project has no media with that id"};
    }

    auto& entry = state_->video[media.value()];
    if (!entry.decoder) {
        auto opened = openVideoDecoder(path->second);
        if (!opened) {
            return opened.error();
        }
        entry.decoder = std::move(*opened);
    }

    auto decoded = entry.decoder->frameAtTime(at);
    if (!decoded) {
        return decoded.error();
    }
    applyOverride(media, *decoded);
    state_->markDisplaySize(media.value(), *decoded);

    render::RgbaImage image;
    if (Status status = render::toLinear(*decoded, image); !status) {
        return status.error();
    }
    // Turned the right way up and resized to the picture's size here rather
    // than told them, as the GPU's frame is: what reads this image measures it
    // in pixels -- the scopes, the trackers, a reframe -- and a point found on
    // a proxy, on anamorphic storage or on a phone's sideways frame has to land
    // where it is in the picture. Turned first, because the picture's size is
    // the turned one.
    if (decoded->rotation() != 0) {
        image = render::rotatedClockwise(image, decoded->rotation());
    }
    if (image.width() != decoded->displayWidth() || image.height() != decoded->displayHeight()) {
        render::RgbaImage full{decoded->displayWidth(), decoded->displayHeight()};
        render::resizeInto(image, full);
        image = std::move(full);
    }
    const render::RgbaImage* stored = state_->cache.insert(media, at, std::move(image));
    if (stored == nullptr) {
        return Error{ErrorCode::Internal,
                     "the frame is larger than the entire cache budget; raise it"};
    }
    return stored;
}

Result<const media::VideoFrame*> ProjectMediaSource::sourceFrameFor(
    model::MediaRefId media, const time::RationalTime& sourceTime) {
    // Pinned to zero for a still, for the same reason as `imageFor`: the GPU
    // path keeps one frame, and re-decoding a photograph on every frame of the
    // sequence because its requested time moved would be the one case where
    // this cache never hits.
    const time::RationalTime sourceAt = state_->stills.count(media.value()) != 0
                                            ? time::RationalTime{0, sourceTime.rate()}
                                            : sourceTime;
    if (media::VideoFrame* memo = state_->findSourceMemo(media.value(), sourceAt)) {
        return memo;
    }

    const auto path = state_->paths.find(media.value());
    if (path == state_->paths.end()) {
        return Error{ErrorCode::NotFound, "this project has no media with that id"};
    }

    auto& entry = state_->video[media.value()];
    if (!entry.decoder) {
        auto opened = openVideoDecoder(path->second);
        if (!opened) {
            return opened.error();
        }
        entry.decoder = std::move(*opened);
    }

    auto decoded = entry.decoder->frameAtTime(sourceAt);
    if (!decoded) {
        return decoded.error();
    }
    applyOverride(media, *decoded);
    state_->markDisplaySize(media.value(), *decoded);
    // No working-space cache here: the GPU converts on upload, so the frame the
    // caller wants is the one the decoder just produced.
    return state_->storeSourceMemo(media.value(), sourceAt, std::move(*decoded));
}

Status ProjectMediaSource::read(model::MediaRefId media, const time::RationalTime& sourceStart,
                                std::int64_t sampleCount, const time::Rational& sampleRate,
                                media::AudioBuffer& out) {
    const auto path = state_->paths.find(media.value());
    if (path == state_->paths.end()) {
        return Error{ErrorCode::NotFound, "this project has no media with that id"};
    }

    auto& entry = state_->audio[media.value()];
    if (!entry.decoder) {
        auto opened = openAudioDecoder(path->second, {}, sampleRate);
        if (!opened) {
            return opened.error();
        }
        entry.decoder = std::move(*opened);
        entry.position = -1;
    }

    const std::int64_t wantedStart = sourceStart.rescaledTo(sampleRate).frames();

    // Only seek when the request is not where the decoder already sits. A
    // render walks each clip forward, so the common case is a continuation and
    // costs nothing; seeking every block would re-prime the decoder constantly.
    if (entry.position != wantedStart) {
        // Land early and discard: audio seeks are only accurate to a packet, so
        // arriving before the target and walking in is the only way to be
        // sample-exact.
        const time::RationalTime landing{
            std::max<std::int64_t>(0, wantedStart - sampleRate.roundToInt() / 2), sampleRate};
        if (Status status = entry.decoder->seek(landing); !status) {
            return status;
        }
        entry.pending = media::AudioBuffer{};
        entry.pendingOffset = 0;
        entry.position = -1;

        while (true) {
            auto block = entry.decoder->nextBuffer();
            if (!block) {
                return block.error();
            }
            const std::int64_t blockStart = block->pts().rescaledTo(sampleRate).frames();
            const std::int64_t blockEnd = blockStart + block->sampleCount();
            if (blockEnd > wantedStart) {
                entry.pending = std::move(*block);
                entry.pendingOffset = std::max<std::int64_t>(0, wantedStart - blockStart);
                entry.position = wantedStart;
                break;
            }
        }
    }

    const std::int32_t channels = entry.pending.isValid() ? entry.pending.channelCount() : 2;
    out = media::AudioBuffer{channels, sampleCount, sampleRate};

    std::int64_t filled = 0;
    while (filled < sampleCount) {
        if (!entry.pending.isValid() || entry.pendingOffset >= entry.pending.sampleCount()) {
            auto block = entry.decoder->nextBuffer();
            if (!block) {
                // Ran out of media. The remainder stays silent, which is the
                // contract: a clip trimmed to the last sample must not fail the
                // whole mix.
                break;
            }
            entry.pending = std::move(*block);
            entry.pendingOffset = 0;
        }
        const std::int64_t available = entry.pending.sampleCount() - entry.pendingOffset;
        const std::int64_t take = std::min(available, sampleCount - filled);
        for (std::int32_t channel = 0; channel < out.channelCount(); ++channel) {
            const std::int32_t from = std::min(channel, entry.pending.channelCount() - 1);
            const float* in = entry.pending.channel(from) + entry.pendingOffset;
            std::copy_n(in, take, out.channel(channel) + filled);
        }
        entry.pendingOffset += take;
        filled += take;
    }

    entry.position = wantedStart + filled;
    return {};
}

}  // namespace zaro::platform::ffmpeg
