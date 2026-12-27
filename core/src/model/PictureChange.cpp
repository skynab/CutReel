#include "zaro/core/model/PictureChange.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/media/Rotation.h"
#include "zaro/core/model/Animation.h"
#include "zaro/core/model/ClipKind.h"
#include "zaro/core/model/Project.h"

namespace zaro::model {
namespace {

/// How much a stretch set by hand may miss the file's pixel aspect and still
/// be read as matching it: a percentage typed to two places, 133 for 4:3.
constexpr double kStretchTolerance = 0.01;

[[nodiscard]] bool animated(const ClipAnimation& animation, Param param) {
    const Curve* curve = animation.find(param);
    return curve != nullptr && !curve->empty();
}

/// Every value on a curve taken to `value * factor + offset`, and every
/// handle's rise with it. A handle's run is a share of its segment, so it stays.
void mapCurve(ClipAnimation& animation, Param param, double factor, double offset = 0.0) {
    if (!animated(animation, param)) {
        return;
    }
    Curve mapped;
    for (Keyframe key : animation.find(param)->keyframes()) {
        key.value = (key.value * factor) + offset;
        key.in.dy *= factor;
        key.out.dy *= factor;
        mapped.set(key);
    }
    animation.curve(param) = std::move(mapped);
}

/// The curves of `from` moved, all at once, to the parameters of `to`.
template <std::size_t N>
void moveCurves(ClipAnimation& animation, const std::array<Param, N>& from,
                const std::array<Param, N>& to) {
    std::array<std::optional<Curve>, N> taken;
    for (std::size_t index = 0; index < N; ++index) {
        if (animated(animation, from[index])) {
            taken[index] = *animation.find(from[index]);
        }
        animation.erase(from[index]);
    }
    for (std::size_t index = 0; index < N; ++index) {
        if (taken[index]) {
            animation.curve(to[index]) = std::move(*taken[index]);
        }
    }
}

/// An angle the same as `degrees`, put between -180 and 180 so that what is
/// left of a correction reads as the tilt it is.
[[nodiscard]] double nearZero(double degrees) {
    double turned = std::fmod(degrees, 360.0);
    if (turned > 180.0) {
        turned -= 360.0;
    } else if (turned <= -180.0) {
        turned += 360.0;
    }
    return turned == 0.0 ? 0.0 : turned;  // never -0, which reads as a setting
}

/// The quarter turn nearest an angle.
[[nodiscard]] std::int32_t nearestQuarter(double degrees) {
    return media::quarterTurn(static_cast<std::int32_t>(std::lround(std::fmod(degrees, 360.0))));
}

/// Whether a clip's own rotation is what stood its picture up: every angle it
/// is set to -- each keyframe's, or its one angle when it has none -- nearer
/// the file's turn than any other quarter turn. A clip stood up and then
/// turned a little over its length is that; one that spins is not.
[[nodiscard]] bool turnedByHand(const Clip& clip, std::int32_t turn) {
    const auto standsUp = [turn](double degrees) {
        return std::isfinite(degrees) && nearestQuarter(degrees) == turn;
    };
    if (!animated(clip.animation, Param::RotationDegrees)) {
        return standsUp(clip.transform.rotationDegrees);
    }
    const auto& keys = clip.animation.find(Param::RotationDegrees)->keyframes();
    return std::all_of(keys.begin(), keys.end(),
                       [&](const Keyframe& key) { return standsUp(key.value); });
}

/// The turn a clip stood its picture up with, taken off it.
void giveBackTurn(Clip& clip, std::int32_t turn) {
    clip.transform.rotationDegrees =
        nearZero(clip.transform.rotationDegrees - static_cast<double>(turn));
    if (animated(clip.animation, Param::RotationDegrees)) {
        // The same amount off every keyframe, so the move between them is the
        // move it was; whole turns off as well, so it starts near upright.
        const double first =
            clip.animation.find(Param::RotationDegrees)->keyframes().front().value - turn;
        const double wholeTurns = 360.0 * std::round(first / 360.0);
        mapCurve(clip.animation, Param::RotationDegrees, 1.0,
                 -(static_cast<double>(turn) + wholeTurns));
    }
}

/// Whether a clip's own scale is what gave its picture the right shape: wider
/// than it is tall by the file's pixel aspect, at every moment it is set at.
[[nodiscard]] bool stretchedByHand(const Clip& clip, double stretch) {
    const Curve* wide = clip.animation.find(Param::ScaleX);
    const Curve* tall = clip.animation.find(Param::ScaleY);
    const auto shaped = [&](double seconds) {
        const double x = Curve::valueOr(wide, seconds, clip.transform.scaleX);
        const double y = Curve::valueOr(tall, seconds, clip.transform.scaleY);
        return y != 0.0 && std::abs((std::abs(x / y) / stretch) - 1.0) < kStretchTolerance;
    };
    bool anyKey = false;
    for (const Curve* curve : {wide, tall}) {
        if (curve == nullptr) {
            continue;
        }
        for (const Keyframe& key : curve->keyframes()) {
            anyKey = true;
            if (!shaped(key.time.toSecondsDouble())) {
                return false;
            }
        }
    }
    return anyKey || shaped(0.0);
}

/// The picture's stored width is drawn `stretch` times as wide.
void followStretch(Clip& clip, double stretch) {
    if (stretchedByHand(clip, stretch)) {
        clip.transform.scaleX /= stretch;
        mapCurve(clip.animation, Param::ScaleX, 1.0 / stretch);
    }
    // A point that was `x` pixels from the centre is now that many times as
    // far. A crop is a share of the side, so it cuts where it did.
    clip.transform.anchorX *= stretch;
    mapCurve(clip.animation, Param::AnchorX, stretch);
}

/// The picture is drawn a quarter turn further clockwise.
void followQuarterTurn(Clip& clip) {
    Transform& t = clip.transform;
    // The sides, clockwise from the top: each goes to the next.
    const std::array<double, 4> crop{t.cropTop, t.cropRight, t.cropBottom, t.cropLeft};
    t.cropRight = crop[0];
    t.cropBottom = crop[1];
    t.cropLeft = crop[2];
    t.cropTop = crop[3];
    moveCurves(clip.animation,
               std::array{Param::CropTop, Param::CropRight, Param::CropBottom, Param::CropLeft},
               std::array{Param::CropRight, Param::CropBottom, Param::CropLeft, Param::CropTop});

    // A point turns with it, about the centre: right of it goes below, below
    // goes left. Down is positive, as it is on the screen.
    const double anchorX = t.anchorX;
    t.anchorX = -t.anchorY;
    t.anchorY = anchorX;
    moveCurves(clip.animation, std::array{Param::AnchorX, Param::AnchorY},
               std::array{Param::AnchorY, Param::AnchorX});
    mapCurve(clip.animation, Param::AnchorX, -1.0);

    // The picture's width is its height now, and a stretch along one is a
    // stretch along the other.
    std::swap(t.scaleX, t.scaleY);
    moveCurves(clip.animation, std::array{Param::ScaleX, Param::ScaleY},
               std::array{Param::ScaleY, Param::ScaleX});
}

}  // namespace

std::size_t followPictureChange(Project& project, MediaRefId media, const PictureChange& change) {
    const std::int32_t turn = media::quarterTurn(change.turn);
    const bool stretched =
        std::isfinite(change.stretch) && change.stretch > 0.0 && change.stretch != 1.0;
    if (turn == 0 && !stretched) {
        return 0;
    }

    std::size_t followed = 0;
    for (const Sequence& listed : project.sequences()) {
        Sequence* sequence = project.findSequence(listed.id());
        for (Track& track : sequence->tracksMutable(TrackKind::Video)) {
            for (const Clip& placed : track.clips()) {
                if (placed.source != media ||
                    clipKindOf(placed, TrackKind::Video) != ClipKind::VideoMedia) {
                    continue;
                }
                Clip& clip = *track.find(placed.id);
                const Clip before = clip;
                // Decided before anything moves: it is the clip as it was set
                // up that was or was not stood up by hand.
                const bool handTurned = turn != 0 && turnedByHand(clip, turn);
                if (stretched) {
                    followStretch(clip, change.stretch);
                }
                for (std::int32_t quarter = 0; quarter < turn / 90; ++quarter) {
                    followQuarterTurn(clip);
                }
                if (handTurned) {
                    giveBackTurn(clip, turn);
                }
                if (!(clip == before)) {
                    ++followed;
                }
            }
        }
    }
    return followed;
}

bool catchUpSavedProbe(Project& project, MediaRefId media, const media::MediaInfo& fresh) {
    MediaRef* ref = nullptr;
    for (MediaRef& candidate : project.mediaMutable()) {
        if (candidate.id == media) {
            ref = &candidate;
        }
    }
    if (ref == nullptr || ref->info.revision >= media::kProbeRevision ||
        ref->info.videoStreams.empty()) {
        return false;
    }
    media::VideoStreamInfo& saved = ref->info.videoStreams.front();
    const media::VideoStreamInfo* found = fresh.primaryVideo();
    if (found == nullptr || found->width != saved.width || found->height != saved.height) {
        return false;
    }
    // Drawn from these now, where the build that saved them drew the stored
    // pixels as they were: the clips set up against that picture are carried
    // over to this one.
    const PictureChange change{
        media::quarterTurn(found->rotationDegrees) - media::quarterTurn(saved.rotationDegrees),
        found->pixelAspect.toDouble() / saved.pixelAspect.toDouble()};
    saved.pixelAspect = found->pixelAspect;
    saved.rotationDegrees = found->rotationDegrees;
    ref->info.revision = media::kProbeRevision;
    followPictureChange(project, media, change);
    return true;
}

}  // namespace zaro::model
