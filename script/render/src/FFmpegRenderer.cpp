#include "zaro/script/FFmpegRenderer.h"

#include <utility>

#include "zaro/platform/ffmpeg/FFmpegRender.h"
#include "zaro/platform/qtext/QtTextRasterizer.h"

namespace zaro::script {

Renderer ffmpegRenderer(std::function<Status()> prepare) {
    Renderer out;
    out.prepare = std::move(prepare);
    out.render = [](const model::Project& project, const RenderSpec& spec,
                    const std::function<void(const RenderUpdate&)>& onUpdate,
                    const std::function<bool()>& keepGoing, RenderReport& report) -> Status {
        platform::ffmpeg::RenderRequest request;
        request.outputPath = spec.path;
        request.sequence = spec.sequence;
        request.startFrame = spec.startFrame;
        request.frameCount = spec.frameCount;
        request.includeAudio = spec.audio;
        request.allowCopy = spec.allowCopy;
        request.videoCodec = spec.videoCodec;
        request.audioCodec = spec.audioCodec;
        request.videoBitRate = spec.videoBitRate;
        request.width = spec.width;
        request.height = spec.height;
        request.onlyRole = spec.role;
        request.alpha = spec.alpha;
        request.bitDepth = spec.bitDepth;

        // Made here because it belongs to the thread that draws with it.
        platform::qtext::QtTextRasterizer text;
        platform::ffmpeg::RenderSummary summary;
        const Status status = platform::ffmpeg::renderSequence(
            project, request,
            [&onUpdate](const platform::ffmpeg::RenderProgress& progress) {
                onUpdate(RenderUpdate{progress.framesDone, progress.framesTotal,
                                      progress.elapsedSeconds});
            },
            keepGoing, &summary, &text);
        report.framesEncoded = summary.framesEncoded;
        report.textLayersSkipped = summary.textLayersSkipped;
        report.copied = summary.copied;
        report.copyReason = summary.copyReason;
        return status;
    };
    return out;
}

}  // namespace zaro::script
