// The renderer a host hands a scripting session: what render.start renders with.
#pragma once

#include <functional>

#include "zaro/core/Error.h"
#include "zaro/script/Session.h"

namespace zaro::script {

/// Renders as the export dialog does, through `platform::ffmpeg::renderSequence`,
/// with text drawn by Qt's font engine -- so a scripted render and an exported
/// one cannot come out different. A file quietly missing its titles is the
/// worst thing a render can deliver.
///
/// The font engine needs a `QGuiApplication`. `prepare` is called on the
/// session's thread before each render is queued, which is where a host with
/// no window makes one; a host that has one already passes nothing.
[[nodiscard]] Renderer ffmpegRenderer(std::function<Status()> prepare = {});

}  // namespace zaro::script
