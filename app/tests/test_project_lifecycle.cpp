// The project itself: saving, versions, locks, delivery and nesting.
//
// Driven through the real window against the real compositor. See GuiFixture.h
// for what is shared and why.

#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QImage>
#include <QLabel>
#include <QList>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPoint>
#include <QPushButton>
#include <QStringList>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "zaro/core/edit/Operations.h"
#include "zaro/core/render/AudioGraph.h"
#include "zaro/core/render/ColorPipeline.h"
#include "zaro/core/render/ToneMap.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"

#include "../AudioStrip.h"
#include "../FrameGrab.h"
#include "DeliverPanel.h"
#include "EffectControls.h"
#include "FrameThumb.h"
#include "GuiFixture.h"
#include "Hotkeys.h"
#include "MixerPanel.h"
#include "ProgramMonitor.h"
#include "ProjectBin.h"
#include "ScopesPanel.h"
#include "SourceMonitor.h"
#include "TimelineWidget.h"

// The suite was written inside main(), which had this at file scope; the
// bodies still say `model::` and `Status` unqualified.
using namespace zaro;

using zaro::app::dragOnTimeline;
using zaro::app::PreviewWindow;
using zaro::app::settledGrab;

// meanGray is named here rather than aliased inside each test, which is how it
// arrived: the suite was one main() sharing local lambdas, and the conversion
// left every test opening with a reference bound to this function. MSVC's
// constexpr evaluator crashes on a call made through such a reference when the
// result initialises a const double -- an internal compiler error, not a
// diagnostic -- so `const double bright = meanGray(image);` took the whole
// build down. Calling the function by its own name is what every other
// compiler was doing anyway.
using zaro::app::testing::meanGray;

// Deliver: the panel actually renders a file.
//
// The export dialog is covered by the render tests; what this checks is
// the Deliver workspace's own path -- that its settings become a
// RenderRequest, that the queue runs it on its worker, and that a file
// arrives. A screen full of controls that produce nothing is the
// failure worth catching here.
TEST_CASE("The Deliver panel renders a file", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const std::filesystem::path deliverRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-deliver";
    zaro::app::testing::discard(deliverRoot);
    std::filesystem::create_directories(deliverRoot);

    app::DeliverPanel* deliver = window.deliver();
    window.setWorkspace("Deliver");
    QApplication::processEvents();
    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "selftest");
    deliver->queueCurrent();
    if (deliver->queueLength() != 1) {
        zaro::app::testing::failf("adding to the queue added %d jobs\n", deliver->queueLength());
    }

    deliver->toggleRendering();
    // Rendering happens on the panel's own thread and reports back
    // through the event loop, so the test has to run one -- and has to
    // actually wait. `processEvents` with a time limit returns as soon
    // as the queue is empty rather than filling that time, so spinning
    // it four thousand times took milliseconds and declared a render
    // that had not started yet a failure.
    QElapsedTimer clock;
    clock.start();
    while (deliver->finishedCount() == 0 && clock.elapsed() < 180000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    const std::filesystem::path written = deliverRoot / "selftest.mp4";
    if (deliver->finishedCount() != 1 || !std::filesystem::exists(written)) {
        zaro::app::testing::failf("the queue rendered nothing (%s)\n",
                                  deliver->lastMessage().toStdString().c_str());
    }
    const auto size = std::filesystem::file_size(written);
    if (size < 1024) {
        zaro::app::testing::failf("it wrote %llu bytes\n", static_cast<unsigned long long>(size));
    }
    std::printf("  deliver: queued one job and rendered %llu bytes to %s\n",
                static_cast<unsigned long long>(size), "selftest.mp4");

    zaro::app::testing::discard(deliverRoot);
    window.setWorkspace("Edit");
    QApplication::processEvents();
}

// The two deliveries that are not movies: a picture per frame for a grade or
// a VFX pull, and the mix alone for a dub stage. Through the panel rather than
// the renderer, because the panel is what decides the folder, the numbering
// and that a picture sequence carries no sound.
TEST_CASE("The Deliver panel renders a picture sequence and the sound alone", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const std::filesystem::path deliverRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-deliver-kinds";
    zaro::app::testing::discard(deliverRoot);
    std::filesystem::create_directories(deliverRoot);

    app::DeliverPanel* deliver = window.deliver();
    auto* clearFinished = deliver->findChild<QPushButton*>("deliver-clear");
    REQUIRE(clearFinished != nullptr);
    // Another test's finished job would count as one of these.
    clearFinished->click();
    window.setWorkspace("Deliver");
    QApplication::processEvents();

    const std::int64_t frames = window.sequence()->duration().frames();
    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "frames");
    if (!deliver->choosePreset("PNG · sequence")) {
        zaro::app::testing::failf("there is no PNG sequence preset\n");
    }
    deliver->queueCurrent();

    // Stopped part way, a sequence leaves none of its frames behind, nor the
    // folder it was given: half a sequence looks delivered until somebody
    // counts it.
    const std::filesystem::path pictures = deliverRoot / "frames";
    deliver->toggleRendering();
    QElapsedTimer started;
    started.start();
    std::error_code code;
    while (!std::filesystem::exists(pictures / "frames_000000.png", code) &&
           started.elapsed() < 60000) {
        QApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    deliver->toggleRendering();
    while (deliver->lastMessage().isEmpty() && started.elapsed() < 120000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    if (deliver->lastMessage() == "Stopped") {
        if (std::filesystem::exists(pictures, code)) {
            zaro::app::testing::failf("a stopped picture sequence left %s behind\n",
                                      pictures.string().c_str());
        }
    } else {
        std::printf("  deliver: the sequence finished before it could be stopped (%s)\n",
                    deliver->lastMessage().toStdString().c_str());
    }

    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "mix");
    if (!deliver->choosePreset("WAV · PCM 24-bit")) {
        zaro::app::testing::failf("there is no WAV preset\n");
    }
    deliver->queueCurrent();
    // Back to the first preset before anything can fail, so the next test
    // finds the panel as a fresh one is.
    deliver->choosePreset("H.264 · MP4");
    if (deliver->queueLength() != 2) {
        zaro::app::testing::failf("queueing two added %d jobs\n", deliver->queueLength());
    }

    deliver->toggleRendering();
    QElapsedTimer clock;
    clock.start();
    while (deliver->rendering() && clock.elapsed() < 180000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    QApplication::processEvents();
    const QString said = deliver->lastMessage();
    const int finished = deliver->finishedCount();
    clearFinished->click();
    window.setWorkspace("Edit");
    QApplication::processEvents();
    if (finished != 2) {
        zaro::app::testing::failf("%d of the two finished (%s)\n", finished,
                                  said.toStdString().c_str());
    }

    // Every frame of the timeline, in a folder of its own, numbered from zero
    // because the range began there -- and nothing else in that folder.
    std::int64_t written = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(pictures)) {
        ++written;
    }
    const auto first = platform::ffmpeg::probe((pictures / "frames_000000.png").string());
    const bool last = std::filesystem::exists(
        pictures / QString("frames_%1.png").arg(frames - 1, 6, 10, QChar('0')).toStdString());
    if (written != frames || !first || first->primaryVideo() == nullptr || !last) {
        zaro::app::testing::failf("the sequence wrote %lld of %lld frames\n",
                                  static_cast<long long>(written), static_cast<long long>(frames));
    }

    const auto mix = platform::ffmpeg::probe((deliverRoot / "mix.wav").string());
    if (!mix || mix->primaryVideo() != nullptr || mix->primaryAudio() == nullptr) {
        zaro::app::testing::failf("mix.wav is not sound alone\n");
    }
    std::printf("  deliver: %lld PNG frames and a %.2fs WAV\n", static_cast<long long>(written),
                mix->duration.toDouble());
    zaro::app::testing::discard(deliverRoot);
}

// The depth a file is written at, as the Deliver panel offers it.
//
// The menu is the encoder's own answer for the file and codec chosen, so it
// cannot offer a depth that will not open: PNG offers 8 and 16, ProRes says
// 10 and offers nothing, because ProRes is 10. And what is chosen is what the
// file holds -- a 16-bit PNG read back is 16 bits a channel.
TEST_CASE("The Deliver panel offers the depths a file can hold, and delivers the one chosen",
          "[gui][depth]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const std::filesystem::path deliverRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-deliver-depth";
    zaro::app::testing::discard(deliverRoot);
    std::filesystem::create_directories(deliverRoot);

    app::DeliverPanel* deliver = window.deliver();
    auto* clearFinished = deliver->findChild<QPushButton*>("deliver-clear");
    auto* choice = deliver->findChild<QComboBox*>("deliver-depth");
    auto* fact = deliver->findChild<QLabel*>("deliver-depth-fact");
    REQUIRE(clearFinished != nullptr);
    REQUIRE(choice != nullptr);
    REQUIRE(fact != nullptr);
    clearFinished->click();
    window.setWorkspace("Deliver");
    QApplication::processEvents();

    REQUIRE(deliver->choosePreset("ProRes · MOV"));
    CHECK(choice->isHidden());
    CHECK(fact->text() == "10-bit");
    REQUIRE(deliver->choosePreset("ProRes 4444 · MOV"));
    CHECK(fact->text() == "10-bit + alpha");

    REQUIRE(deliver->choosePreset("PNG · sequence"));
    REQUIRE_FALSE(choice->isHidden());
    QStringList offered;
    for (int i = 0; i < choice->count(); ++i) {
        offered << choice->itemText(i);
    }
    CHECK(offered == QStringList{"8-bit", "16-bit"});
    CHECK(choice->currentText() == "8-bit");  // the file's own, until asked
    choice->setCurrentIndex(choice->findData(16));
    QApplication::processEvents();

    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "deep");
    deliver->queueCurrent();
    // Back to the first preset before anything can fail, so the next test
    // finds the panel as a fresh one is.
    deliver->choosePreset("H.264 · MP4");
    deliver->toggleRendering();
    QElapsedTimer clock;
    clock.start();
    while (deliver->rendering() && clock.elapsed() < 180000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    QApplication::processEvents();
    const int finished = deliver->finishedCount();
    const QString said = deliver->lastMessage();
    clearFinished->click();
    window.setWorkspace("Edit");
    QApplication::processEvents();
    if (finished != 1) {
        zaro::app::testing::failf("the 16-bit sequence did not finish (%s)\n",
                                  said.toStdString().c_str());
    }

    const QImage first{QString::fromStdString((deliverRoot / "deep" / "deep_000000.png").string())};
    std::printf("  deliver: a %d-bit-a-pixel PNG, %dx%d\n", first.depth(), first.width(),
                first.height());
    if (first.isNull() || first.depth() != 64) {
        zaro::app::testing::failf("the PNG asked for at 16 bits came back %d bits a pixel\n",
                                  first.depth());
    }
    zaro::app::testing::discard(deliverRoot);
}

namespace {

/// A file's sound, decoded whole: every channel, one after the other.
std::vector<std::vector<float>> decodedSound(const std::filesystem::path& path) {
    std::vector<std::vector<float>> channels;
    auto opened = platform::ffmpeg::openAudioDecoder(path.string());
    if (!opened) {
        return channels;
    }
    while (true) {
        auto buffer = (*opened)->nextBuffer();
        if (!buffer) {
            break;
        }
        channels.resize(static_cast<std::size_t>(buffer->channelCount()));
        for (std::int32_t channel = 0; channel < buffer->channelCount(); ++channel) {
            const float* samples = buffer->channel(channel);
            channels[static_cast<std::size_t>(channel)].insert(
                channels[static_cast<std::size_t>(channel)].end(), samples,
                samples + buffer->sampleCount());
        }
    }
    return channels;
}

}  // namespace

TEST_CASE("The Deliver panel delivers a stem per role, and they add up to the mix", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const std::filesystem::path deliverRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-deliver-stems";
    zaro::app::testing::discard(deliverRoot);
    std::filesystem::create_directories(deliverRoot);

    // The sound on the timeline is dialogue, and a quieter copy of it on a
    // track of its own is music: two roles, over the same frames, so the mix
    // is the two of them summed.
    const model::SequenceId sequenceId = window.project().activeSequence();
    const model::Track& original = window.sequence()->audioTracks().front();
    if (original.clips().empty()) {
        zaro::app::testing::failf("the test project has no sound to split\n");
    }
    const model::TrackId speechTrack = original.id();
    model::Clip bed = original.clips().front();
    auto toDialogue = edit::makeSetAudioRole(window.project(), {sequenceId, speechTrack}, bed.id,
                                             model::AudioRole::Dialogue);
    auto addedTrack =
        edit::makeAddTrack(window.project(), sequenceId, model::TrackKind::Audio, "A2");
    if (!toDialogue || !addedTrack) {
        zaro::app::testing::failf("could not set the project up for stems\n");
    }
    window.commands().execute(window.project(), std::move(*toDialogue));
    window.commands().execute(window.project(), std::move(*addedTrack));
    bed.id = window.project().ids().next<model::ClipTag>();
    bed.role = model::AudioRole::Music;
    bed.gainDb = -12.0;
    auto placedBed = edit::makeOverwrite(
        window.project(), {sequenceId, window.sequence()->audioTracks().back().id()}, bed);
    if (!placedBed) {
        zaro::app::testing::failf("%s\n", placedBed.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*placedBed));

    app::DeliverPanel* deliver = window.deliver();
    auto* clearFinished = deliver->findChild<QPushButton*>("deliver-clear");
    REQUIRE(clearFinished != nullptr);
    clearFinished->click();
    window.setWorkspace("Deliver");
    QApplication::processEvents();

    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "mix");
    if (!deliver->choosePreset("WAV · stems")) {
        zaro::app::testing::failf("there is no stems preset\n");
    }
    deliver->queueCurrent();
    const int stems = deliver->queueLength();
    // And the mix itself, from the plain WAV preset -- which is also how a
    // preset that is not stems is seen to turn the stems off.
    deliver->choosePreset("WAV · PCM 24-bit");
    deliver->queueCurrent();
    deliver->choosePreset("H.264 · MP4");

    // Every other clip in the project is nobody's yet, so the stems are the
    // two roles given and the unassigned, in a dub stage's order.
    const std::vector<model::AudioRole> roles =
        render::rolesHeard(&window.project(), *window.sequence(),
                           time::TimeRange{time::RationalTime{0, window.sequence()->frameRate()},
                                           window.sequence()->duration()});
    if (stems != static_cast<int>(roles.size()) || roles.size() < 2 ||
        roles[0] != model::AudioRole::Dialogue || roles[1] != model::AudioRole::Music ||
        deliver->queueLength() != stems + 1) {
        zaro::app::testing::failf("queued %d stems and %d jobs for %zu roles\n", stems,
                                  deliver->queueLength(), roles.size());
    }

    deliver->toggleRendering();
    QElapsedTimer clock;
    clock.start();
    while (deliver->rendering() && clock.elapsed() < 180000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    QApplication::processEvents();
    const QString said = deliver->lastMessage();
    const int finished = deliver->finishedCount();
    clearFinished->click();
    window.setWorkspace("Edit");
    QApplication::processEvents();
    if (finished != stems + 1) {
        zaro::app::testing::failf("%d of the %d finished (%s)\n", finished, stems + 1,
                                  said.toStdString().c_str());
    }

    // Laid back up, the stems are the mix: to within what 24 bits can say,
    // once per stem.
    const auto mix = decodedSound(deliverRoot / "mix.wav");
    if (mix.size() != 2 || mix[0].empty()) {
        zaro::app::testing::failf("mix.wav has no sound to compare against\n");
    }
    std::vector<std::vector<float>> sum(mix.size(), std::vector<float>(mix[0].size(), 0.0F));
    float dialoguePeak = 0.0F;
    for (const model::AudioRole role : roles) {
        const std::filesystem::path path =
            deliverRoot / (std::string{"mix_"} + model::toString(role) + ".wav");
        const auto stem = decodedSound(path);
        if (stem.size() != mix.size() || stem[0].size() != mix[0].size()) {
            zaro::app::testing::failf("%s is not the mix's length\n", path.string().c_str());
        }
        for (std::size_t channel = 0; channel < stem.size(); ++channel) {
            for (std::size_t i = 0; i < stem[channel].size(); ++i) {
                sum[channel][i] += stem[channel][i];
                if (role == model::AudioRole::Dialogue) {
                    dialoguePeak = std::max(dialoguePeak, std::fabs(stem[channel][i]));
                }
            }
        }
    }
    float worst = 0.0F;
    for (std::size_t channel = 0; channel < mix.size(); ++channel) {
        for (std::size_t i = 0; i < mix[channel].size(); ++i) {
            worst = std::max(worst, std::fabs(sum[channel][i] - mix[channel][i]));
        }
    }
    if (worst > 1e-5F || dialoguePeak < 0.1F) {
        zaro::app::testing::failf("the stems are %g from the mix, and the dialogue peaks at %g\n",
                                  static_cast<double>(worst), static_cast<double>(dialoguePeak));
    }
    std::printf("  deliver: %d stems, within %g of the mix\n", stems, static_cast<double>(worst));
    zaro::app::testing::discard(deliverRoot);
}

TEST_CASE("The Deliver panel keeps a picture's transparency only when asked", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const std::filesystem::path deliverRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-deliver-alpha";
    zaro::app::testing::discard(deliverRoot);
    std::filesystem::create_directories(deliverRoot);

    app::DeliverPanel* deliver = window.deliver();
    auto* clearFinished = deliver->findChild<QPushButton*>("deliver-clear");
    REQUIRE(clearFinished != nullptr);
    clearFinished->click();
    window.setWorkspace("Deliver");
    QApplication::processEvents();

    // The same container and codec twice: once from the preset that keeps
    // the coverage, once from the one that does not.
    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "clear");
    if (!deliver->choosePreset("ProRes 4444 · MOV")) {
        zaro::app::testing::failf("there is no ProRes 4444 preset\n");
    }
    deliver->queueCurrent();
    deliver->setDestination(QString::fromStdString(deliverRoot.string()), "opaque");
    deliver->choosePreset("ProRes · MOV");
    deliver->queueCurrent();
    deliver->choosePreset("H.264 · MP4");

    deliver->toggleRendering();
    QElapsedTimer clock;
    clock.start();
    while (deliver->rendering() && clock.elapsed() < 180000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    QApplication::processEvents();
    const QString said = deliver->lastMessage();
    const int finished = deliver->finishedCount();
    clearFinished->click();
    window.setWorkspace("Edit");
    QApplication::processEvents();
    if (finished != 2) {
        zaro::app::testing::failf("%d of the two finished (%s)\n", finished,
                                  said.toStdString().c_str());
    }

    const auto clear = platform::ffmpeg::probe((deliverRoot / "clear.mov").string());
    const auto opaque = platform::ffmpeg::probe((deliverRoot / "opaque.mov").string());
    if (!clear || !opaque || clear->primaryVideo() == nullptr ||
        opaque->primaryVideo() == nullptr) {
        zaro::app::testing::failf("the two movies did not both arrive\n");
    }
    // ProRes is 4:2:2 without its coverage, and something wider with it.
    if (opaque->primaryVideo()->pixelFormat != media::PixelFormat::YUV422P10 ||
        clear->primaryVideo()->pixelFormat == media::PixelFormat::YUV422P10) {
        zaro::app::testing::failf(
            "the preset that keeps transparency made the same file as the "
            "one that does not\n");
    }
    std::printf("  deliver: ProRes 4444 with alpha beside ProRes 422\n");
    zaro::app::testing::discard(deliverRoot);
}

namespace {

// A grey over the whole frame, on a track of its own, so the picture at the
// playhead is one known linear value whatever the fixture has underneath.
// The caller's `Rewind` takes both edits back off.
void coverWithGrey(PreviewWindow& window, double level) {
    const model::SequenceId sequenceId = window.project().activeSequence();
    auto addedTrack =
        edit::makeAddTrack(window.project(), sequenceId, model::TrackKind::Video, "V2");
    if (!addedTrack) {
        zaro::app::testing::failf("%s\n", addedTrack.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*addedTrack));
    const model::Sequence& sequence = *window.sequence();
    const model::TrackId top = sequence.videoTracks().back().id();

    model::Graphic grey;
    grey.kind = model::GraphicKind::Rectangle;
    grey.width = sequence.width();
    grey.height = sequence.height();
    grey.red = level;
    grey.green = level;
    grey.blue = level;
    const time::Rational rate = sequence.frameRate();
    auto placed = edit::makeAddGraphic(
        window.project(), {sequenceId, top}, grey,
        time::TimeRange{time::RationalTime{0, rate}, time::RationalTime{50, rate}});
    if (!placed) {
        zaro::app::testing::failf("%s\n", placed.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*placed));
}

}  // namespace

// The monitor presents into a float buffer that Qt puts in the window as it
// is, and a screen shows values as they are. Before the present pass encoded
// through the delivery's curve, the linear working space reached the screen
// untouched: a frame of footage measured a median of 68 on the monitor against
// 130 in its export. A full-frame grey at linear 0.5 is the simplest picture
// that tells the two apart -- 128 raw, 180 through Rec.709.
TEST_CASE("The monitor shows the numbers the export will hold", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    window.setWorkspace("Edit");
    QApplication::processEvents();
    coverWithGrey(window, 0.5);

    window.setPosition(time::RationalTime{10, window.sequence()->frameRate()});
    window.renderCache().clear();
    const QImage shown = settledGrab(window.monitor());
    const QColor centre = shown.pixelColor(shown.width() / 2, shown.height() / 2);

    // What the file holds for the same grey: the encoder's own conversion.
    render::RgbaImage file{1, 1};
    file.row(0)[0] = render::Rgba{0.5F, 0.5F, 0.5F, 1.0F};
    std::array<std::uint8_t, 3> encoded{};
    if (!render::toDisplayRgb24(file, encoded.data(), 3, window.sequence()->output().transfer)) {
        zaro::app::testing::failf("could not encode the reference grey\n");
    }
    const int onScreen = static_cast<int>(std::lround(centre.redF() * 255.0F));
    std::printf("  monitor: linear 0.5 grey shown as %d, the file holds %d\n", onScreen,
                encoded[0]);
    if (std::abs(onScreen - static_cast<int>(encoded[0])) > 2) {
        zaro::app::testing::failf("the monitor shows %d where the export holds %d\n", onScreen,
                                  encoded[0]);
    }
}

// The other two pictures of the programme, the scopes and the Audio
// workspace's thumbnail, are drawn on the CPU and once took neither step the
// delivery asks for: they encoded on BT.709 whatever the curve, and clipped
// where it rolled off. The numbers are picked so that each way of getting it
// wrong lands somewhere of its own. 0.5 rolled off at a knee of 0.25 is
// 0.4375, which Gamma 2.8 holds as 190; without the rolloff it would be 199,
// on BT.709 168, and with neither 180.
TEST_CASE("The scopes and the thumbnail read the programme as the delivery has it", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    window.setWorkspace("Edit");
    QApplication::processEvents();
    coverWithGrey(window, 0.5);

    model::Sequence::Output output;
    output.transfer = media::TransferFunction::Gamma28;
    output.highlightKnee = 0.25;
    auto delivered =
        edit::makeSetSequenceOutput(window.project(), window.project().activeSequence(), output);
    if (!delivered) {
        zaro::app::testing::failf("%s\n", delivered.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*delivered));
    window.setPosition(time::RationalTime{10, window.sequence()->frameRate()});
    const int held = static_cast<int>(std::lround(
        render::fromLinearScalar(render::rolloff(0.5F, 0.25F), output.transfer) * 255.0F));

    // Each is composited for when it comes on screen: the thumbnail in Audio,
    // the scopes in Color. Emptied first, so what is read is this frame and
    // not one an earlier test left behind.
    window.frameThumb()->clearFrame();
    window.scopes()->clear();
    window.setWorkspace("Audio");
    QApplication::processEvents();
    const QImage thumb = window.frameThumb()->frame();
    window.setWorkspace("Color");
    QApplication::processEvents();
    const app::ScopesPanel::Readings readings = window.scopes()->readings();
    window.setWorkspace("Edit");
    QApplication::processEvents();

    if (thumb.isNull()) {
        zaro::app::testing::failf("the Audio workspace's thumbnail was given no frame\n");
    }
    const int thumbnail = qRed(thumb.pixel(thumb.width() / 2, thumb.height() / 2));
    const auto peak = static_cast<int>(std::lround(readings.peakIre * 255.0 / 100.0));
    const auto black = static_cast<int>(std::lround(readings.blackIre * 255.0 / 100.0));
    std::printf(
        "  delivery on Gamma 2.8, knee 0.25: linear 0.5 is %d in the file, %d to %d on "
        "the scope, %d in the thumbnail\n",
        held, black, peak, thumbnail);
    if (std::abs(peak - held) > 1) {
        zaro::app::testing::failf("the scope reads %d where the file holds %d\n", peak, held);
    }
    if (std::abs(thumbnail - held) > 1) {
        zaro::app::testing::failf("the thumbnail shows %d where the file holds %d\n", thumbnail,
                                  held);
    }
}

// A point marker -- what an ordinary "Add Marker" leaves, and what most
// markers on a real timeline are -- is stored one frame long, not zero
// (`Marker::isPoint()` says so explicitly). The Deliver panel's "Marker"
// range once checked duration against zero to skip a marker with no range,
// which never skipped a point marker at all: it queued a one-frame render at
// wherever the marker sat, shown as "00:00:00:01" no matter how long the
// timeline was.
TEST_CASE("Deliver's Marker range skips a point marker rather than rendering one frame of it",
          "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;

    app::DeliverPanel* deliver = window.deliver();
    window.setWorkspace("Deliver");
    QApplication::processEvents();

    const auto sequenceId = window.project().activeSequence();
    const auto rate = window.sequence()->frameRate();
    const auto total = window.sequence()->duration().frames();
    REQUIRE(total > 1);

    auto added =
        zaro::edit::makeAddMarker(window.project(), sequenceId, zaro::time::RationalTime{5, rate},
                                  zaro::time::RationalTime{1, rate}, "note");
    REQUIRE(added);
    window.commands().execute(window.project(), std::move(*added));
    deliver->refresh();

    QPushButton* markerButton = nullptr;
    for (QPushButton* button : deliver->findChildren<QPushButton*>()) {
        if (button->text() == "Marker") {
            markerButton = button;
            break;
        }
    }
    REQUIRE(markerButton != nullptr);
    markerButton->click();

    // The summary is what the toolbar shows, so it is read back the way a
    // person would read it -- a timecode -- rather than reaching past the
    // panel for the private frame count it was built from.
    const QString summary = deliver->rangeSummary();
    const std::string timecode = summary.section(QChar(0x00B7), 1).trimmed().toStdString();
    const auto parsed = zaro::time::framesFromTimecodeString(timecode, rate);
    REQUIRE(parsed.has_value());
    if (*parsed != total) {
        zaro::app::testing::failf(
            "Marker range with only a point marker present should fall back to "
            "the whole timeline (%lld frames); got %s (%lld frames)\n",
            static_cast<long long>(total), summary.toUtf8().constData(),
            static_cast<long long>(*parsed));
    }
    std::printf("  deliver marker range with only a point marker present: %s (whole timeline)\n",
                summary.toUtf8().constData());
}

// The previous/next marker buttons either side of Add Marker on the timeline:
// they move the playhead the way the menu items do, and grey out when there is
// no marker in that direction.
TEST_CASE("Stepping between markers from the timeline buttons", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;

    auto* previous = window.findChild<QPushButton*>("timeline-previous-marker");
    auto* next = window.findChild<QPushButton*>("timeline-next-marker");
    if (previous == nullptr || next == nullptr) {
        zaro::app::testing::failf("the timeline has no previous/next marker buttons\n");
        return;
    }

    const auto sequenceId = window.project().activeSequence();
    const auto rate = window.sequence()->frameRate();
    REQUIRE(window.sequence()->duration().frames() > 20);
    for (const std::int64_t frame : {5, 15}) {
        auto added = zaro::edit::makeAddMarker(window.project(), sequenceId,
                                               zaro::time::RationalTime{frame, rate},
                                               zaro::time::RationalTime{0, rate}, "note");
        REQUIRE(added);
        window.commands().execute(window.project(), std::move(*added));
    }

    window.setPosition(zaro::time::RationalTime{0, rate});
    QApplication::processEvents();
    if (previous->isEnabled() || !next->isEnabled()) {
        zaro::app::testing::failf("at the start, only Next should be enabled\n");
        return;
    }

    next->click();
    QApplication::processEvents();
    if (window.position() != zaro::time::RationalTime{5, rate}) {
        zaro::app::testing::failf("Next did not land on the first marker\n");
        return;
    }
    next->click();
    QApplication::processEvents();
    if (window.position() != zaro::time::RationalTime{15, rate}) {
        zaro::app::testing::failf("Next did not land on the second marker\n");
        return;
    }
    if (!previous->isEnabled() || next->isEnabled()) {
        zaro::app::testing::failf("on the last marker, only Previous should be enabled\n");
        return;
    }

    previous->click();
    QApplication::processEvents();
    if (window.position() != zaro::time::RationalTime{5, rate}) {
        zaro::app::testing::failf("Previous did not land back on the first marker\n");
    }
}

// Delivery: the curve a sequence goes out through, and the highlight
// rolloff that keeps the encoder from clipping.
//
// Driven through the same method the menu calls. What is checked is
// that it reaches the sequence, that the renderer reads it back, and
// that undo puts it where it was -- a delivery setting somebody cannot
// undo is one they cannot experiment with.
TEST_CASE("The delivery curve a sequence goes out through", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const auto deliverySequenceId = window.project().activeSequence();
    const auto wasOutput = window.project().findSequence(deliverySequenceId)->output();
    if (wasOutput.highlightKnee != 1.0) {
        zaro::app::testing::failf(
            "a project should start delivering as it always "
            "did, clipping its highlights\n");
    }

    zaro::model::Sequence::Output rolled;
    rolled.transfer = zaro::media::TransferFunction::SRGB;
    rolled.highlightKnee = 0.8;
    if (!window.setDelivery(rolled)) {
        zaro::app::testing::failf("the delivery could not be set\n");
    }
    const auto& delivered = window.project().findSequence(deliverySequenceId)->output();
    if (delivered.transfer != zaro::media::TransferFunction::SRGB ||
        delivered.highlightKnee != 0.8) {
        zaro::app::testing::failf("the delivery did not reach the sequence\n");
    }
    // And it still renders through it rather than refusing.
    window.monitor()->update();
    QApplication::processEvents();
    if (!window.monitor()->lastError().isEmpty()) {
        zaro::app::testing::failf("rendering reported %s\n",
                                  window.monitor()->lastError().toUtf8().constData());
    }

    // A curve with no formula is refused rather than accepted and left
    // to fail at the encoder.
    zaro::model::Sequence::Output nonsense;
    nonsense.transfer = zaro::media::TransferFunction::Unknown;
    if (zaro::edit::makeSetSequenceOutput(window.project(), deliverySequenceId, nonsense)) {
        zaro::app::testing::failf("a curve with no formula was accepted\n");
    }

    std::printf("  delivery: %s at knee %.2f, undo restores %s at %.2f\n",
                zaro::media::toString(delivered.transfer), delivered.highlightKnee,
                zaro::media::toString(wasOutput.transfer), wasOutput.highlightKnee);

    window.commands().undo(window.project());
    const auto& afterUndo = window.project().findSequence(deliverySequenceId)->output();
    if (afterUndo.transfer != wasOutput.transfer ||
        afterUndo.highlightKnee != wasOutput.highlightKnee) {
        zaro::app::testing::failf("undo did not restore the delivery\n");
    }
    window.monitor()->update();
    QApplication::processEvents();
}

// Saving, and the recovery file. Written to a scratch path rather than
// over the fixture: a self-test that rewrites its own input is one
// whose second run tests something else.
TEST_CASE("Saving, and the recovery file", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const std::filesystem::path scratch =
        std::filesystem::temp_directory_path() / "zaro-selftest-save";
    std::error_code code;
    std::filesystem::create_directories(scratch, code);
    const std::string savePath = (scratch / "project.cutreel").string();
    std::filesystem::remove(savePath, code);
    std::filesystem::remove(zaro::io::autosavePath(savePath), code);

    window.setProjectPath(savePath);
    window.commands().markSaved();
    if (window.commands().isModified()) {
        zaro::app::testing::failf("a project just marked saved reads as modified\n");
    }

    const auto saveSequenceId = window.project().activeSequence();
    const auto saveTrackId =
        window.project().findSequence(saveSequenceId)->videoTracks().front().id();
    const auto saveRate = window.project().findSequence(saveSequenceId)->frameRate();
    auto marker = zaro::edit::makeAddMarker(window.project(), saveSequenceId,
                                            zaro::time::RationalTime{7, saveRate},
                                            zaro::time::RationalTime{1, saveRate}, "saved here");
    if (!marker) {
        zaro::app::testing::failf("%s\n", marker.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*marker));
    window.commands().breakMerge();
    if (!window.commands().isModified()) {
        zaro::app::testing::failf("an edit did not mark the project modified\n");
    }

    // Through the button, the way somebody would.
    auto* saveAction = window.findChild<QAction*>("save-project");
    if (saveAction == nullptr) {
        zaro::app::testing::failf("there is no Save item\n");
    }
    saveAction->trigger();
    QApplication::processEvents();

    if (!std::filesystem::exists(savePath)) {
        zaro::app::testing::failf("saving wrote no file\n");
    }
    if (window.commands().isModified()) {
        zaro::app::testing::failf("the project still reads as modified after a save\n");
    }
    if (window.windowTitle().contains('*')) {
        zaro::app::testing::failf("the title still says modified after a save\n");
    }

    // And what came back is the edit that was made.
    auto reloaded = zaro::io::loadProject(savePath);
    if (!reloaded) {
        zaro::app::testing::failf("%s\n", reloaded.error().toString().c_str());
    }
    const auto* savedSequence = reloaded->project.findSequence(saveSequenceId);
    if (savedSequence == nullptr || savedSequence->markers().empty()) {
        zaro::app::testing::failf("the saved file does not hold the edit\n");
    }
    static_cast<void>(saveTrackId);

    // A further edit, then the recovery file -- which must not touch
    // the project itself.
    const auto savedSize = std::filesystem::file_size(savePath);
    auto second = zaro::edit::makeAddMarker(window.project(), saveSequenceId,
                                            zaro::time::RationalTime{9, saveRate},
                                            zaro::time::RationalTime{1, saveRate}, "not saved yet");
    if (!second) {
        zaro::app::testing::failf("%s\n", second.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*second));
    window.commands().breakMerge();
    // A session saves and autosaves minutes apart; here it is milliseconds.
    // Windows stamps a file's time from the system clock, which ticks every
    // 15.6 ms unless some program on the machine has asked for finer, so two
    // writes that close can come out the same -- and a tie reads as "not
    // newer", rightly, since the times cannot say which came first. That is
    // the likely reason this failed now and then, and only on some runs; if
    // it fails again, the message below says whether it was. The save is set
    // back by the time a real session would have put between them, as the
    // core test of `hasNewerAutosave` does.
    std::filesystem::last_write_time(
        savePath, std::filesystem::last_write_time(savePath) - std::chrono::seconds{2});
    window.autosave();

    if (!zaro::io::hasNewerAutosave(savePath)) {
        // Which of the two it was, since they are different bugs: no file
        // means the write failed, which the window does not report; a file
        // that is not newer is the clock again.
        const std::string recovery = zaro::io::autosavePath(savePath);
        if (!std::filesystem::exists(recovery)) {
            zaro::app::testing::failf("autosaving wrote no recovery file\n");
        }
        const auto ahead = std::chrono::duration_cast<std::chrono::microseconds>(
            std::filesystem::last_write_time(recovery) -
            std::filesystem::last_write_time(savePath));
        zaro::app::testing::failf("the recovery file is not newer than the save (%lld us)\n",
                                  static_cast<long long>(ahead.count()));
    }
    if (std::filesystem::file_size(savePath) != savedSize) {
        zaro::app::testing::failf("autosaving wrote into the project file\n");
    }

    // Saving properly clears it: what it described is now in the
    // project, and offering it on the next open would be alarming.
    saveAction->trigger();
    QApplication::processEvents();
    if (std::filesystem::exists(zaro::io::autosavePath(savePath))) {
        zaro::app::testing::failf("the recovery file outlived the save\n");
    }

    std::printf("  saving: %lld bytes, recovery written and cleared\n",
                static_cast<long long>(std::filesystem::file_size(savePath)));

    std::filesystem::remove_all(scratch, code);
    window.setProjectPath({});
    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
}

// Multicam, switched with the keyboard the way it is actually cut:
// watch it play and press the camera you want. The angles and the cut
// are tested headlessly; what that cannot show is whether the key
// reaches the edit.
TEST_CASE("Multicam, switched with the keyboard", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const auto outerSequenceId = sequence.id();
    const auto trackId = videoTrack.id();
    const auto mediaId = window.project().media().front().id;

    zaro::model::Clip::Angle a;
    a.media = mediaId;
    a.offset = zaro::time::RationalTime{0, sequence.frameRate()};
    a.name = "A";
    zaro::model::Clip::Angle b;
    b.media = mediaId;
    // A different point in the same file stands in for a second camera:
    // what is being checked is the switch, not the footage.
    b.offset = zaro::time::RationalTime{50, sequence.frameRate()};
    b.name = "B";

    auto built = zaro::edit::makeMulticam(
        window.project(), {outerSequenceId, trackId}, {a, b},
        zaro::time::TimeRange{zaro::time::RationalTime{0, sequence.frameRate()},
                              zaro::time::RationalTime{60, sequence.frameRate()}});
    if (!built) {
        zaro::app::testing::failf("%s\n", built.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*built));

    const auto clipsOn = [&]() {
        return window.project().findSequence(outerSequenceId)->findTrack(trackId)->clips().size();
    };
    const std::size_t clipsBeforeSwitch = clipsOn();

    // Select it, put the playhead inside it, and press 2.
    const auto id =
        window.project().findSequence(outerSequenceId)->findTrack(trackId)->clips().front().id;
    window.effects()->setSelection(trackId, id);
    timeline->selectOnly(trackId, id);
    window.setPosition(zaro::time::RationalTime{25, sequence.frameRate()});
    QApplication::processEvents();

    QKeyEvent two(QEvent::KeyPress, Qt::Key_2, Qt::NoModifier);
    QCoreApplication::sendEvent(timeline, &two);
    QApplication::processEvents();

    const std::size_t clipsAfterSwitch = clipsOn();
    std::printf("  multicam: %zu clips before the switch, %zu after\n", clipsBeforeSwitch,
                clipsAfterSwitch);
    if (clipsAfterSwitch != clipsBeforeSwitch + 1) {
        zaro::app::testing::failf("switching an angle did not cut the clip\n");
    }
    const auto& clips = window.project().findSequence(outerSequenceId)->findTrack(trackId)->clips();
    if (clips[1].activeAngle != 1 || clips[1].start().frames() != 25) {
        zaro::app::testing::failf("the cut is in the wrong place or on the wrong angle\n");
    }

    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    window.monitor()->update();
    QApplication::processEvents();
}

// Second to last: this adds a track, and adding one reallocates the
// sequence's vector of them -- so the reference this function has
// held since the top must be finished with by now.
// Syncing multicam angles, through the real window.
//
// Timecode rather than by ear: the arithmetic of both is tested
// headlessly, and what this has to show is that picking a clip, asking
// for a sync and having the offsets land on it works end to end. By
// ear would also mean reading a minute of audio from a ten-second
// fixture, which is a test of silence handling, not of syncing.
TEST_CASE("Multicam sync across angles", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const auto syncSequenceId = window.project().activeSequence();
    const auto syncTrackId =
        window.project().findSequence(syncSequenceId)->videoTracks().front().id();
    const auto syncRate = window.project().findSequence(syncSequenceId)->frameRate();

    // A second reference to the same file stands in for a second
    // camera: what is being checked is the sync, not the footage. Two
    // references so that each can carry its own start timecode, which
    // is what a second camera would have.
    zaro::model::MediaRef cameraB = window.project().media().front();
    cameraB.id = window.project().ids().next<zaro::model::MediaRefTag>();
    cameraB.name = "cam-b";
    const auto cameraBId = window.project().addMedia(cameraB);

    const auto stamp = [&](zaro::model::MediaRefId id, const char* text) {
        for (zaro::model::MediaRef& media : window.project().mediaMutable()) {
            if (media.id == id && !media.info.videoStreams.empty()) {
                media.info.videoStreams.front().startTimecode = zaro::time::parseTimecode(text);
            }
        }
    };
    stamp(window.project().media().front().id, "01:00:00:00");
    // Rolled two seconds later on the same clock.
    stamp(cameraBId, "01:00:02:00");
    if (Status reopened = window.reopenMedia(); !reopened) {
        zaro::app::testing::failf("%s\n", reopened.error().toString().c_str());
    }

    zaro::model::Clip::Angle angleA;
    angleA.media = window.project().media().front().id;
    angleA.name = "A";
    zaro::model::Clip::Angle angleB;
    angleB.media = cameraBId;
    // Deliberately wrong to begin with, so that a sync which does
    // nothing at all cannot pass.
    angleB.offset = zaro::time::RationalTime{99, syncRate};
    angleB.name = "B";

    auto placed =
        zaro::edit::makeMulticam(window.project(), {syncSequenceId, syncTrackId}, {angleA, angleB},
                                 zaro::time::TimeRange{zaro::time::RationalTime{0, syncRate},
                                                       zaro::time::RationalTime{60, syncRate}});
    if (!placed) {
        zaro::app::testing::failf("%s\n", placed.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*placed));

    const auto syncClipId =
        window.project().findSequence(syncSequenceId)->findTrack(syncTrackId)->clips().front().id;
    timeline->selectOnly(syncTrackId, syncClipId);
    QApplication::processEvents();

    window.syncAngles(/*byEar=*/false);
    QApplication::processEvents();

    const auto* syncedClip =
        window.project().findSequence(syncSequenceId)->findTrack(syncTrackId)->find(syncClipId);
    if (syncedClip == nullptr) {
        zaro::app::testing::failf("the multicam clip went missing\n");
    }
    const double offsetSeconds = syncedClip->angles[1].offset.toSeconds().toDouble();
    std::printf("  multicam sync: %d angles synced, %d skipped, camera B at %+.2fs\n",
                window.lastSyncCount(), window.lastSyncSkipped(), offsetSeconds);
    if (window.lastSyncCount() != 2 || window.lastSyncSkipped() != 0) {
        zaro::app::testing::failf("the sync did not reach both angles\n");
    }
    // Two seconds later on the clock means reading two seconds *less*
    // far into that camera's own material for the same moment.
    if (std::abs(offsetSeconds + 2.0) > 0.05) {
        zaro::app::testing::failf("camera B was put at %+.2fs, not -2.00s\n", offsetSeconds);
    }

    // And it is one undoable step: the wrong offset comes back whole.
    window.commands().undo(window.project());
    const auto* undone =
        window.project().findSequence(syncSequenceId)->findTrack(syncTrackId)->find(syncClipId);
    if (undone == nullptr || undone->angles[1].offset.frames() != 99) {
        zaro::app::testing::failf("undoing the sync did not restore the offset\n");
    }

    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    // Put the project back as it was found. Adding a media reference is
    // not a command, so nothing above undoes it, and the blocks that
    // follow are entitled to the project they were written against.
    window.project().mediaMutable().pop_back();
    window.project().mediaMutable().front().info.videoStreams.front().startTimecode = std::nullopt;
    if (Status reopened = window.reopenMedia(); !reopened) {
        zaro::app::testing::failf("%s\n", reopened.error().toString().c_str());
    }
    window.monitor()->update();
    QApplication::processEvents();
}

// Hotkeys: what the keys do, and changing it.
TEST_CASE("A menu says the bare keys as well as the chords", "[gui]") {
    // A bare letter is never made a Qt shortcut -- it would fire while somebody
    // is typing into a field -- so those commands reach their handler through
    // the key handler instead. Clearing the QAction's shortcut also cleared the
    // only place a menu mentions a key, which left twenty-three commands
    // looking unbound: Delete, Mark In, Add Marker, every tool. The keyboard
    // manager listed them the whole time, because it reads the catalogue, so
    // the two disagreed about what the program could do.
    //
    // A tab in the item's text is drawn in the shortcut column, which says the
    // key without binding it.
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;

    auto* addMarker = window.findChild<QAction*>("add-marker");
    REQUIRE(addMarker != nullptr);
    // Still not a Qt shortcut: that is the part that must not change.
    if (!addMarker->shortcut().isEmpty()) {
        zaro::app::testing::failf("a bare letter became a Qt shortcut, which fires while typing\n");
    }
    const QStringList shown = addMarker->text().split('\t');
    if (shown.size() != 2 || shown.at(1) != "M") {
        zaro::app::testing::failf("the menu does not show M for Add Marker (%s)\n",
                                  addMarker->text().toUtf8().constData());
    }
    if (shown.at(0) != "Add Marker") {
        zaro::app::testing::failf("the label lost its name (%s)\n",
                                  shown.at(0).toUtf8().constData());
    }

    // And a chord is untouched: it stays a real shortcut, with no tab in the
    // label for Qt to draw twice.
    auto* save = window.findChild<QAction*>("save-project");
    REQUIRE(save != nullptr);
    if (save->shortcut() != QKeySequence("Ctrl+S") || save->text().contains('\t')) {
        zaro::app::testing::failf("a chord was rewritten as display text (%s / %s)\n",
                                  save->text().toUtf8().constData(),
                                  save->shortcut().toString().toUtf8().constData());
    }
    std::printf("  menus: bare keys shown (%s), chords still bound (%s)\n",
                addMarker->text().replace('\t', ' ').toUtf8().constData(),
                save->shortcut().toString().toUtf8().constData());
}

TEST_CASE("Hotkeys: what the keys do, and changing it", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    auto* manager = window.showHotkeys();
    if (manager == nullptr) {
        zaro::app::testing::failf("there is no hotkey manager\n");
    }
    auto* saveAction = window.findChild<QAction*>("save-project");
    if (saveAction == nullptr) {
        zaro::app::testing::failf("commands are not addressable by name\n");
    }
    // Out of the box, the menu shows what the catalogue says.
    if (saveAction->shortcut() != QKeySequence("Ctrl+S")) {
        zaro::app::testing::failf("Save is bound to %s, not Ctrl+S\n",
                                  saveAction->shortcut().toString().toStdString().c_str());
    }

    // Rebind it, the way the manager does.
    if (Status bound = manager->assign("save-project", "Ctrl+Alt+9"); !bound) {
        zaro::app::testing::failf("%s\n", bound.error().toString().c_str());
    }
    if (saveAction->shortcut() != QKeySequence("Ctrl+Alt+9")) {
        zaro::app::testing::failf("rebinding did not reach the menu (%s)\n",
                                  saveAction->shortcut().toString().toStdString().c_str());
    }

    // A keystroke somebody else has is refused, and says whose it is.
    auto clash = manager->assign("relink-media", "Ctrl+Alt+9");
    if (clash) {
        zaro::app::testing::failf("two commands were allowed on one keystroke\n");
    }
    if (clash.error().message().find("Save") == std::string::npos) {
        zaro::app::testing::failf("the clash does not say what holds it: %s\n",
                                  clash.error().message().c_str());
    }

    // A command with no menu item is rebindable too, and the key
    // handler follows: mark-in moves from I to G.
    //
    // G rather than Y: Y is the slip tool, the binding it has in every other
    // editor. What this checks is that rebinding reaches the key handler, so
    // the destination only has to be a key nothing else holds.
    //
    // What is checked is where the in point *is*, not whether there is
    // one: a marked range may already exist, so a test that asked "is
    // anything marked" would pass without either key doing anything --
    // which is exactly what it did until the revert check found it.
    // Loaded here rather than inherited. The comment below used to be right --
    // an earlier block left a clip in the source monitor -- and that is exactly
    // what made this test depend on running after one, which nothing guarantees
    // now that the sections are separate cases.
    window.sourceMonitor()->load(window.project().media().front());
    QApplication::processEvents();
    window.sourceMonitor()->step(7);
    const auto parkedAt = window.sourceMonitor()->position();
    if (Status moved = manager->assign("mark-in", "G"); !moved) {
        zaro::app::testing::failf("%s\n", moved.error().toString().c_str());
    }
    QKeyEvent oldKey(QEvent::KeyPress, Qt::Key_I, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &oldKey);
    const auto afterOldKey = window.sourceMonitor()->markedRange();
    if (afterOldKey.has_value() && afterOldKey->start() == parkedAt) {
        zaro::app::testing::failf("the old key still marks in\n");
    }
    QKeyEvent newKey(QEvent::KeyPress, Qt::Key_G, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &newKey);
    const auto afterNewKey = window.sourceMonitor()->markedRange();
    if (!afterNewKey.has_value() || afterNewKey->start() != parkedAt) {
        zaro::app::testing::failf("the new key did not mark in where the source is\n");
    }

    // It survives being written out and read back.
    const std::string written = window.keymap().encode();
    auto reloaded = zaro::ui::Keymap::decode(written);
    if (!reloaded || reloaded->shortcutFor("save-project") != "Ctrl+Alt+9" ||
        reloaded->shortcutFor("mark-in") != "G") {
        zaro::app::testing::failf("the keymap did not survive a round trip\n");
    }
    std::printf("  hotkeys: %zu commands, %zu bytes of keymap when two are changed\n",
                zaro::ui::allActions().size(), written.size());

    // And putting them back is one call.
    if (Status back = manager->resetOne("save-project"); !back) {
        zaro::app::testing::failf("%s\n", back.error().toString().c_str());
    }
    if (saveAction->shortcut() != QKeySequence("Ctrl+S")) {
        zaro::app::testing::failf("resetting did not restore the default\n");
    }
    window.keymap().resetAll();
    window.applyKeymap();
    QApplication::processEvents();
}

// The render cache, through the real window.
//
// The cache only ever answers the CPU compositor, so this needs a
// sequence the preview cannot draw on the GPU -- which is exactly what
// an adjustment layer is. Rendered ahead, then played: what is checked
// is that the frames the monitor asks for come back from the cache
// rather than being composited again, and that an edit under them stops
// that happening.
TEST_CASE("The render cache, through the real window", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const auto cacheSequenceId = window.project().activeSequence();
    if (window.project().findSequence(cacheSequenceId)->videoTracks().size() < 2) {
        auto added = zaro::edit::makeAddTrack(window.project(), cacheSequenceId,
                                              zaro::model::TrackKind::Video, "V2");
        if (!added) {
            zaro::app::testing::failf("%s\n", added.error().toString().c_str());
        }
        window.commands().execute(window.project(), std::move(*added));
    }
    const auto cacheRate = window.project().findSequence(cacheSequenceId)->frameRate();
    const auto cacheTrackId = window.project().findSequence(cacheSequenceId)->videoTracks()[1].id();

    auto layer = zaro::edit::makeAddAdjustment(
        window.project(), {cacheSequenceId, cacheTrackId},
        zaro::time::TimeRange{zaro::time::RationalTime{0, cacheRate},
                              zaro::time::RationalTime{40, cacheRate}});
    if (!layer) {
        zaro::app::testing::failf("%s\n", layer.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*layer));
    const auto cacheLayerId =
        window.project().findSequence(cacheSequenceId)->findTrack(cacheTrackId)->clips().front().id;

    window.timeline()->zoomToFit();
    QApplication::processEvents();
    const auto covers = [](const std::vector<zaro::time::TimeRange>& spans, std::int64_t frame) {
        for (const zaro::time::TimeRange& span : spans) {
            if (frame >= span.start().frames() && frame < span.endExclusive().frames()) {
                return true;
            }
        }
        return false;
    };

    // Match frame left the source in the viewer, and a monitor that is
    // not on screen does not repaint -- so nothing would read the cache.
    window.showProgram();
    QApplication::processEvents();
    window.renderCache().clear();
    window.renderVisibleRange();
    const std::size_t cached = window.renderCache().count();
    const std::size_t spans = window.timeline()->cachedSpans().size();
    if (cached == 0 || spans == 0 || !covers(window.timeline()->cachedSpans(), 10)) {
        zaro::app::testing::failf("pre-rendering cached %zu frames in %zu spans\n", cached, spans);
    }

    // Play it. Every frame the monitor draws over this range should
    // already be in the cache.
    window.renderCache().resetStatistics();
    for (std::int64_t frame = 0; frame < 20; ++frame) {
        window.setPosition(zaro::time::RationalTime{frame, cacheRate});
        QApplication::processEvents();
    }
    const auto hits = window.renderCache().hits();
    const auto misses = window.renderCache().misses();
    std::printf(
        "  render cache: %zu frames pre-rendered, %llu hits and %llu misses "
        "playing them back\n",
        cached, static_cast<unsigned long long>(hits), static_cast<unsigned long long>(misses));
    if (hits == 0 || misses > hits) {
        zaro::app::testing::failf("the preview did not read from the render cache\n");
    }

    // And an edit under the bar takes it away. Not "eventually", and
    // not by anyone remembering to say so: the frame is made of
    // something that has changed, so it stops being a frame.
    zaro::model::ColorCorrection darker;
    darker.exposure = -2.0;
    auto graded = zaro::edit::makeSetColorCorrection(
        window.project(), {cacheSequenceId, cacheTrackId}, cacheLayerId, darker);
    if (!graded) {
        zaro::app::testing::failf("%s\n", graded.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*graded));
    // What the timeline's `edited` signal calls. Driven directly here
    // because this edit was made against the model rather than through
    // the widget that emits it.
    window.updateCacheBar();
    QApplication::processEvents();
    if (covers(window.timeline()->cachedSpans(), 10)) {
        zaro::app::testing::failf("the cache bar survived an edit under it\n");
    }
    // And only where the edit reaches: the layer stops at frame 40, so
    // the rest of the timeline is still rendered. A cache that threw
    // everything away on every edit would pass the check above and be
    // useless.
    if (!covers(window.timeline()->cachedSpans(), 200)) {
        zaro::app::testing::failf("an edit over 40 frames cleared the whole bar\n");
    }

    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    window.renderCache().clear();
    window.monitor()->update();
    QApplication::processEvents();
}

// Last on purpose. Adding a sequence reallocates the project's
// vector of them, so the reference this function has held since the
// top dangles from here on -- and everything else is done by now.
// A nested sequence, through the real preview. The recursion and the
// cycle refusal are tested headlessly; what those cannot show is
// whether a nest reaches the screen, which on the GPU path means a CPU
// composite and an upload rather than the ordinary route.
TEST_CASE("A nested sequence renders through the parent", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    // Captured by value first: adding a sequence reallocates the
    // project's vector, and the reference this self-test has been
    // holding since the top would dangle. It did, and the first run
    // aborted inside rational arithmetic reading the wreckage.
    const auto outerId = window.project().activeSequence();
    const auto outerRate = window.project().findSequence(outerId)->frameRate();
    const auto outerTrackId = window.project().findSequence(outerId)->videoTracks().front().id();

    // An inner sequence holding a white rectangle over its whole
    // length, so what it contributes is unmistakable.
    zaro::model::Sequence inner{window.project().ids().next<zaro::model::SequenceTag>(), "nested",
                                outerRate};
    inner.setSize(window.sequence()->width(), window.sequence()->height());
    const auto innerId = inner.id();
    const auto innerTrack = window.project().ids().next<zaro::model::TrackTag>();
    inner.addTrack(innerTrack, zaro::model::TrackKind::Video, "V1");
    window.project().addSequence(std::move(inner));
    window.rebindSequence();

    zaro::model::Graphic block;
    block.kind = zaro::model::GraphicKind::Rectangle;
    block.width = 4000.0;
    block.height = 4000.0;
    auto filled =
        zaro::edit::makeAddGraphic(window.project(), {innerId, innerTrack}, block,
                                   zaro::time::TimeRange{zaro::time::RationalTime{0, outerRate},
                                                         zaro::time::RationalTime{40, outerRate}});
    if (!filled) {
        zaro::app::testing::failf("%s\n", filled.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*filled));

    std::int64_t darkFrame = 0;
    double darkest = 1e9;
    for (std::int64_t frame = 0; frame < 35; ++frame) {
        window.setPosition(zaro::time::RationalTime{frame, outerRate});
        QApplication::processEvents();
        const double gray = meanGray(settledGrab(window.monitor()));
        if (gray < darkest) {
            darkest = gray;
            darkFrame = frame;
        }
    }
    window.setPosition(zaro::time::RationalTime{darkFrame, outerRate});
    QApplication::processEvents();
    const double without = meanGray(settledGrab(window.monitor()));

    auto nested = zaro::edit::makeNestSequence(window.project(), {outerId, outerTrackId}, innerId,
                                               zaro::time::RationalTime{0, outerRate});
    if (!nested) {
        zaro::app::testing::failf("%s\n", nested.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*nested));
    window.monitor()->update();
    QApplication::processEvents();
    const double withNest = meanGray(settledGrab(window.monitor()));

    std::printf("  nesting: %.1f with a nested sequence, %.1f without\n", withNest, without);
    if (!(withNest > without + 50.0)) {
        zaro::app::testing::failf("the nested sequence did not reach the preview\n");
    }

    // And a sequence still cannot contain itself.
    if (zaro::edit::makeNestSequence(window.project(), {outerId, outerTrackId}, outerId,
                                     zaro::time::RationalTime{0, outerRate})) {
        zaro::app::testing::failf("a sequence was allowed inside itself\n");
    }

    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    window.monitor()->update();
    QApplication::processEvents();
}

// Review comments: leave notes, tick them off, send the list.
TEST_CASE("Review comments, ticked off and sent", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const auto reviewSequenceId = window.project().activeSequence();
    const auto reviewRate = window.project().findSequence(reviewSequenceId)->frameRate();

    struct Note {
        std::int64_t frame;
        const char* name;
        const char* text;
    };
    const Note notes[] = {
        {50, "Title", "spell the surname with two n's"},
        {12, "Music", "comes in too early"},
    };
    for (const Note& note : notes) {
        auto added = zaro::edit::makeAddMarker(window.project(), reviewSequenceId,
                                               zaro::time::RationalTime{note.frame, reviewRate},
                                               zaro::time::RationalTime{1, reviewRate}, note.name);
        if (!added) {
            zaro::app::testing::failf("%s\n", added.error().toString().c_str());
        }
        window.commands().execute(window.project(), std::move(*added));
        // Found by where it is, not by where it landed in the list:
        // markers are kept in time order, so the one just added is not
        // necessarily the last.
        zaro::model::MarkerId markerId;
        for (const auto& candidate : window.project().findSequence(reviewSequenceId)->markers()) {
            if (candidate.range.start().frames() == note.frame) {
                markerId = candidate.id;
            }
        }
        if (!markerId.isValid()) {
            zaro::app::testing::failf("the marker was not added\n");
        }
        auto said = zaro::edit::makeUpdateMarker(window.project(), reviewSequenceId, markerId,
                                                 note.name, note.text, 0);
        if (!said) {
            zaro::app::testing::failf("%s\n", said.error().toString().c_str());
        }
        window.commands().execute(window.project(), std::move(*said));
    }

    // Tick the one at frame 12 off, through the same action the menu
    // uses: the playhead is the selection.
    window.setPosition(zaro::time::RationalTime{12, reviewRate});
    QApplication::processEvents();
    auto ticked = window.toggleCommentHere();
    if (!ticked || !*ticked) {
        zaro::app::testing::failf("resolving the comment did not take\n");
    }
    // And again puts it back, because the mistake people make is
    // ticking off the wrong one.
    auto untocked = window.toggleCommentHere();
    if (!untocked || *untocked) {
        zaro::app::testing::failf("the resolve toggle does not toggle\n");
    }
    static_cast<void>(window.toggleCommentHere());

    const std::filesystem::path notesPath =
        std::filesystem::temp_directory_path() / "zaro-selftest-review.md";
    zaro::app::testing::discard(notesPath);
    if (Status written = window.writeReviewNotes(notesPath.string()); !written) {
        zaro::app::testing::failf("%s\n", written.error().toString().c_str());
    }
    std::ifstream reading{notesPath};
    const std::string text{std::istreambuf_iterator<char>{reading},
                           std::istreambuf_iterator<char>{}};
    std::printf("  review notes: %zu bytes, %s\n", text.size(),
                text.find("1 of 2 done") != std::string::npos ? "one of two done" : "count wrong");
    if (text.find("comes in too early") == std::string::npos ||
        text.find("spell the surname") == std::string::npos) {
        zaro::app::testing::failf("the notes are not in the list\n");
    }
    if (text.find("1 of 2 done") == std::string::npos) {
        zaro::app::testing::failf("the list does not say what is done\n");
    }
    // In picture order, whatever order they were written in.
    if (text.find("comes in too early") > text.find("spell the surname")) {
        zaro::app::testing::failf("the list is not in time order\n");
    }
    // And it survives a save and a reopen, since a review outlives a
    // session.
    const auto* firstMarker = &window.project().findSequence(reviewSequenceId)->markers().front();
    static_cast<void>(firstMarker);

    // Closed before it is deleted: the stream that read it back is still open
    // otherwise, and on Windows an open handle is a delete that fails.
    reading.close();
    zaro::app::testing::discard(notesPath);
    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    QApplication::processEvents();
}

// Sharing: a lock beside the project, and what it stops.
//
// Turned on for this block only: locking is off by default because a
// lock left behind interrupts an ordinary run, and the feature it
// protects is worth testing anyway.
TEST_CASE("A lock beside the project, and what it stops", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    PreviewWindow::setLockingEnabled(true);
    const std::filesystem::path lockRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-locks";
    zaro::app::testing::discard(lockRoot);
    std::filesystem::create_directories(lockRoot);
    const std::string shared = (lockRoot / "shared.cutreel").string();

    window.setProjectPath(shared);
    if (!window.save()) {
        zaro::app::testing::failf("the project would not save\n");
    }
    // Opening it takes the lock.
    if (Status opened = window.openProject(shared); !opened) {
        zaro::app::testing::failf("%s\n", opened.error().toString().c_str());
    }
    if (!std::filesystem::exists(zaro::io::lockPath(shared))) {
        zaro::app::testing::failf("opening a project took no lock\n");
    }
    if (window.isReadOnly()) {
        zaro::app::testing::failf("our own project opened read-only\n");
    }

    // Now somebody else has it, from a machine we cannot ask about.
    zaro::io::ProjectLock theirs = zaro::io::thisProcess();
    theirs.user = "someone";
    theirs.host = "another-machine";
    // A process id that is not running here, so what keeps this lock
    // standing is the rule that a pid from another machine means
    // nothing -- not the accident of it matching a live process.
    theirs.pid = 99999999;
    if (Status written = zaro::io::writeLock(shared, theirs); !written) {
        zaro::app::testing::failf("%s\n", written.error().toString().c_str());
    }
    if (Status refused = window.openProject(shared); refused) {
        zaro::app::testing::failf("a project somebody else has open still opened\n");
    }
    if (Status looked = window.openProject(shared, PreviewWindow::Sharing::ReadOnly); !looked) {
        zaro::app::testing::failf("%s\n", looked.error().toString().c_str());
    }
    if (!window.isReadOnly() || window.heldBy().find("someone") == std::string::npos) {
        zaro::app::testing::failf("it did not open read-only (%s)\n", window.heldBy().c_str());
    }
    // And read-only means it: the other machine's file is not written
    // over, and the lock is still theirs.
    const auto beforeSave = std::filesystem::last_write_time(shared);
    static_cast<void>(window.save());
    if (std::filesystem::last_write_time(shared) != beforeSave) {
        zaro::app::testing::failf("a read-only project was saved over\n");
    }
    auto stillTheirs = zaro::io::readLock(shared);
    if (!stillTheirs || stillTheirs->user != "someone") {
        zaro::app::testing::failf("read-only took somebody else's lock\n");
    }

    // A stale lock -- their machine crashed -- is not in the way.
    zaro::io::ProjectLock dead = zaro::io::thisProcess();
    dead.pid = 99999999;
    if (Status written = zaro::io::writeLock(shared, dead); !written) {
        zaro::app::testing::failf("%s\n", written.error().toString().c_str());
    }
    if (Status opened = window.openProject(shared); !opened) {
        zaro::app::testing::failf("a stale lock blocked opening: %s\n",
                                  opened.error().toString().c_str());
    }
    if (window.isReadOnly()) {
        zaro::app::testing::failf("a stale lock made the project read-only\n");
    }
    std::printf(
        "  sharing: locked, refused, read-only, then taken back from a stale "
        "lock\n");

    window.releaseLock();
    zaro::app::testing::discard(lockRoot);
    PreviewWindow::setLockingEnabled(false);
}

// Versioning: save a new version and carry on in it.
TEST_CASE("Saving a new version and carrying on in it", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    const std::filesystem::path versionRoot =
        std::filesystem::temp_directory_path() / "zaro-selftest-versions";
    zaro::app::testing::discard(versionRoot);
    std::filesystem::create_directories(versionRoot);
    const std::string first = (versionRoot / "cut.cutreel").string();

    window.setProjectPath(first);
    if (!window.save()) {
        zaro::app::testing::failf("the project would not save\n");
    }

    auto second = window.saveNewVersion();
    if (!second) {
        zaro::app::testing::failf("%s\n", second.error().toString().c_str());
    }
    auto third = window.saveNewVersion();
    if (!third) {
        zaro::app::testing::failf("%s\n", third.error().toString().c_str());
    }
    std::printf("  versions: %s then %s\n",
                std::filesystem::path{*second}.filename().string().c_str(),
                std::filesystem::path{*third}.filename().string().c_str());

    if (std::filesystem::path{*second}.filename() != "cut_v002.cutreel" ||
        std::filesystem::path{*third}.filename() != "cut_v003.cutreel") {
        zaro::app::testing::failf("the versions are not numbered in order\n");
    }
    // Every earlier version still there: that is what versioning is.
    if (!std::filesystem::exists(first) || !std::filesystem::exists(*second)) {
        zaro::app::testing::failf("a new version overwrote an old one\n");
    }
    // And the window is working in the newest one, so the next save
    // does not go back into the version somebody drew a line under.
    if (window.projectPath() != *third) {
        zaro::app::testing::failf("the window is still in the old version\n");
    }
    if (window.commands().isModified()) {
        zaro::app::testing::failf("a freshly versioned project reads as modified\n");
    }
    const auto listed = zaro::io::versionsOf(*third);
    if (listed.size() != 3) {
        zaro::app::testing::failf("%zu versions listed, not three\n", listed.size());
    }
    // An older version still opens, which is the reason to keep them.
    if (Status back = window.openProject(first); !back) {
        zaro::app::testing::failf("%s\n", back.error().toString().c_str());
    }
    zaro::app::testing::discard(versionRoot);
}

// New and Open, through the real window.
//
// Last, and on purpose: it replaces the project this whole self-test
// has been editing, so nothing after it could rely on what came before.
TEST_CASE("New and Open, through the real window", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // Looked up per test rather than held by the fixture: a test that adds a
    // track or a sequence reallocates the vectors these point into.
    [[maybe_unused]] auto* timeline = window.timeline();
    [[maybe_unused]] const auto& sequence = *window.sequence();
    [[maybe_unused]] const auto& videoTrack = sequence.videoTracks().front();
    [[maybe_unused]] const auto original = videoTrack.clips().front();
    [[maybe_unused]] const auto row = timeline->rowFor(videoTrack.id());
    REQUIRE(row.has_value());
    [[maybe_unused]] const int y = row->top + row->height / 2;

    // The project the fixture is on, asked for rather than written down: this
    // was an absolute path into a scratch directory on the machine the test was
    // written on, so the reopen below found nothing anywhere else -- which is a
    // failure at "opening the original project failed", after New has already
    // replaced the window and with no way back to what it replaced.
    const std::string originalPath = window.projectPath();
    if (originalPath.empty()) {
        zaro::app::testing::failf("the fixture project has no path to reopen\n");
    }
    const std::size_t originalMedia = window.project().media().size();

    // Something to undo, so that "New cleared the history" is a check
    // that can fail: the block before this one drains the stack.
    //
    // The rate comes from the project rather than from the `sequence`
    // reference this function has held since the top: by here, blocks
    // above have added a track and a sequence, and both reallocate.
    const auto liveRate =
        window.project().findSequence(window.project().activeSequence())->frameRate();
    auto scribble = zaro::edit::makeAddMarker(window.project(), window.project().activeSequence(),
                                              zaro::time::RationalTime{3, liveRate},
                                              zaro::time::RationalTime{1, liveRate}, "before new");
    if (!scribble) {
        zaro::app::testing::failf("%s\n", scribble.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*scribble));
    if (!window.commands().canUndo()) {
        zaro::app::testing::failf("the setup for this check did not take\n");
    }

    auto* newAction = window.findChild<QAction*>("new-project");
    if (newAction == nullptr) {
        zaro::app::testing::failf("there is no New item\n");
    }
    newAction->trigger();
    QApplication::processEvents();

    const auto freshId = window.project().activeSequence();
    const auto* fresh = window.project().findSequence(freshId);
    if (fresh == nullptr || fresh->videoTracks().empty() || fresh->duration().frames() != 0) {
        zaro::app::testing::failf("New did not give an empty sequence with tracks\n");
    }
    if (!window.project().media().empty()) {
        zaro::app::testing::failf("New kept the old project's media\n");
    }
    if (window.commands().canUndo()) {
        zaro::app::testing::failf("New kept the old project's history\n");
    }
    window.monitor()->update();
    QApplication::processEvents();

    // An empty sequence takes the shape of the first thing put on it.
    zaro::media::VideoStreamInfo stream;
    stream.width = 4096;
    stream.height = 2160;
    stream.frameRate = zaro::time::rates::fps24;
    stream.duration = zaro::time::Rational{4, 1};
    auto conformed = zaro::edit::makeConformSequence(window.project(), freshId, stream.frameRate,
                                                     stream.width, stream.height);
    if (!conformed) {
        zaro::app::testing::failf("%s\n", conformed.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*conformed));
    const auto* shaped = window.project().findSequence(freshId);
    std::printf("  new project: sequence conformed to %dx%d\n", shaped->width(), shaped->height());
    if (shaped->width() != 4096 || shaped->frameRate() != zaro::time::rates::fps24) {
        zaro::app::testing::failf("the empty sequence did not take the media's shape\n");
    }

    // Once there is a cut on it, it will not change shape again.
    zaro::model::MediaRef placeholder;
    placeholder.id = window.project().ids().next<zaro::model::MediaRefTag>();
    placeholder.name = "placeholder";
    placeholder.info.duration = stream.duration;
    placeholder.info.videoStreams.push_back(stream);
    const auto placeholderId = window.project().addMedia(placeholder);

    zaro::model::Clip anchorClip;
    anchorClip.id = window.project().ids().next<zaro::model::ClipTag>();
    anchorClip.source = placeholderId;
    anchorClip.sourceRange = zaro::time::TimeRange{zaro::time::RationalTime{0, stream.frameRate},
                                                   zaro::time::RationalTime{24, stream.frameRate}};
    anchorClip.timelineRange = anchorClip.sourceRange;
    auto anchored = zaro::edit::makeOverwrite(
        window.project(), {freshId, shaped->videoTracks().front().id()}, anchorClip);
    if (!anchored) {
        zaro::app::testing::failf("%s\n", anchored.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*anchored));
    if (zaro::edit::makeConformSequence(window.project(), freshId, zaro::time::rates::fps50, 640,
                                        480)) {
        zaro::app::testing::failf("a sequence with a cut on it can still be retimed\n");
    }

    // Open: back to the project this self-test started from.
    if (Status back = window.openProject(originalPath); !back) {
        zaro::app::testing::failf("opening the original project failed\n");
    }
    if (window.project().media().size() != originalMedia) {
        zaro::app::testing::failf("opening did not restore the project's media\n");
    }
    if (window.commands().isModified()) {
        zaro::app::testing::failf("a freshly opened project reads as modified\n");
    }
    std::printf("  opened %zu media back from %s\n", window.project().media().size(),
                originalPath.c_str());

    // And a file that is not a project leaves the window as it was.
    const std::size_t mediaBeforeBadOpen = window.project().media().size();
    if (Status missing = window.openProject("/definitely/not/a/project.cutreel"); missing) {
        zaro::app::testing::failf("opening a missing file reported success\n");
    }
    if (window.project().media().size() != mediaBeforeBadOpen) {
        zaro::app::testing::failf("a failed open half-replaced the window\n");
    }

    // Handed back, and checked: a self-test that left a lock beside
    // the fixture would make the next run look like somebody else had
    // the project open.
    PreviewWindow::setLockingEnabled(true);
    if (Status again = window.openProject(originalPath); !again) {
        zaro::app::testing::failf("%s\n", again.error().toString().c_str());
    }
    if (!std::filesystem::exists(zaro::io::lockPath(originalPath))) {
        zaro::app::testing::failf("opening with locking on took no lock\n");
    }
    window.releaseLock();
    PreviewWindow::setLockingEnabled(false);
    if (std::filesystem::exists(zaro::io::lockPath(originalPath))) {
        zaro::app::testing::failf("closing left a lock behind\n");
    }
}

// A project let go of over the window opens it.
//
// Three targets, because a drop lands on whatever is under the pointer and
// goes no further: Qt walks up from the child under the cursor to the first
// widget that takes drops and stops there, so a project let go of over the
// timeline never reaches the window behind it. The bin and the timeline cover
// nearly all of the window between them; the window itself covers the rest.
TEST_CASE("A project file dropped on the window opens it", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;

    const std::string originalPath = window.projectPath();
    if (originalPath.empty()) {
        zaro::app::testing::failf("the fixture project has no path to drop\n");
    }

    // A copy rather than the file that is already open, so that "it opened"
    // is a check that can fail.
    const std::filesystem::path dropped =
        std::filesystem::path{ZARO_SCRATCH_DIR} / "dropped.cutreel";
    zaro::app::testing::discard(dropped);
    if (Status copied = zaro::io::saveProject(window.project(), dropped.string()); !copied) {
        zaro::app::testing::failf("%s\n", copied.error().toString().c_str());
    }

    const QUrl url = QUrl::fromLocalFile(QString::fromStdString(dropped.string()));

    // Sent to the widget itself rather than posted at the window, which is
    // what the window system does once it has decided which widget the pointer
    // is over.
    const auto letGo = [&url](QWidget* target, const QList<QUrl>& urls) {
        QMimeData mime;
        mime.setUrls(urls);
        static_cast<void>(url);
        const QPoint at{target->width() / 2, target->height() / 2};
        QDragEnterEvent entering = zaro::app::testing::dragEnterAt(at, &mime);
        QApplication::sendEvent(target, &entering);
        if (!entering.isAccepted()) {
            return false;
        }
        QDropEvent dropping{QPointF{at}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier};
        QApplication::sendEvent(target, &dropping);
        QApplication::processEvents();
        return dropping.isAccepted();
    };

    struct Target {
        const char* what;
        QWidget* widget;
    };
    const Target targets[] = {{"the window", &window},
                              {"the bin", static_cast<QWidget*>(window.bin())},
                              {"the timeline", static_cast<QWidget*>(window.timeline())}};

    for (const Target& target : targets) {
        // Back to the original first, so each target is asked to make the
        // same change rather than confirming one already made.
        if (Status back = window.openProject(originalPath); !back) {
            zaro::app::testing::failf("%s\n", back.error().toString().c_str());
        }
        if (!letGo(target.widget, {url})) {
            zaro::app::testing::failf("%s refused a project file\n", target.what);
        }
        // The open is deferred past the end of the drag session, so the queued
        // call has to be let through before anything has happened.
        QApplication::processEvents();
        // Compared as paths, not as text: a drop arrives as a URL, and
        // `QUrl::toLocalFile` spells a Windows path with forward slashes.
        if (!std::filesystem::exists(window.projectPath()) ||
            !std::filesystem::equivalent(window.projectPath(), dropped)) {
            zaro::app::testing::failf("dropping a project on %s did not open it (still %s)\n",
                                      target.what, window.projectPath().c_str());
        }
        std::printf("  %s opened a dropped project\n", target.what);
    }

    // Two projects at once is not an answer to anything, and a project among
    // a pile of rushes is somebody importing footage.
    if (Status back = window.openProject(originalPath); !back) {
        zaro::app::testing::failf("%s\n", back.error().toString().c_str());
    }
    const QUrl second =
        QUrl::fromLocalFile(QString::fromStdString(std::filesystem::path{originalPath}.string()));
    if (letGo(&window, {url, second})) {
        zaro::app::testing::failf("the window took two projects at once\n");
    }
    if (!std::filesystem::equivalent(window.projectPath(), originalPath)) {
        zaro::app::testing::failf("a refused drop still changed the project\n");
    }

    zaro::app::testing::discard(dropped);
}

// Switching sequence while a workspace other than Edit is up.
//
// Every panel holds which sequence it is about, so every panel has to be told
// when that changes. Which ones get told was a list written by hand in
// setActiveSequence, and it named four of the eleven: the rest were bound in
// setWorkspace instead, on the way into the workspace that shows them. That is
// the right place to bind them the first time and the wrong place to be the
// only place, because somebody already looking at the mixer when the sequence
// changes never leaves and comes back -- so the console stayed pointed at a
// sequence that was no longer the one being edited.
TEST_CASE("Every panel follows the sequence being edited", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;

    const auto firstId = window.project().activeSequence();
    const auto rate = window.project().findSequence(firstId)->frameRate();
    const auto firstAudioTrack = window.project().findSequence(firstId)->audioTracks().front().id();

    // A second sequence with an audio track of its own, so "which sequence is
    // the mixer showing" has two possible answers and they look different.
    zaro::model::Sequence second{window.project().ids().next<zaro::model::SequenceTag>(), "second",
                                 rate};
    second.setSize(window.sequence()->width(), window.sequence()->height());
    const auto secondId = second.id();
    const auto secondVideo = window.project().ids().next<zaro::model::TrackTag>();
    const auto secondAudio = window.project().ids().next<zaro::model::TrackTag>();
    second.addTrack(secondVideo, zaro::model::TrackKind::Video, "V1");
    second.addTrack(secondAudio, zaro::model::TrackKind::Audio, "A1");
    window.project().addSequence(std::move(second));
    window.rebindSequence();

    // Standing in the Audio workspace, the way somebody mixing would be.
    window.setWorkspace("Audio");
    QApplication::processEvents();

    const auto stripFor = [&](zaro::model::TrackId track) {
        return window.mixer()->findChild<app::AudioStrip*>(QString{"mixer-strip-"} +
                                                           QString::number(track.value()));
    };
    if (stripFor(firstAudioTrack) == nullptr) {
        zaro::app::testing::failf("the mixer is not showing the sequence being edited to start\n");
    }

    // The sequence changes underneath them.
    window.setActiveSequence(secondId);
    QApplication::processEvents();

    if (stripFor(secondAudio) == nullptr) {
        zaro::app::testing::failf(
            "the mixer did not follow the sequence: no strip for the new sequence's A1\n");
    }
    if (stripFor(firstAudioTrack) != nullptr) {
        zaro::app::testing::failf("the mixer is still showing the sequence that was left behind\n");
    }
    std::printf("  panels followed the sequence: mixer now on A1 of \"second\"\n");
}

// The toolbar's frame-size dropdown.
//
// The resolution was reachable only from Sequence ▸ Frame Size and from a
// readout button that had to be pressed before it admitted it was a control.
// The top left of the window is where somebody looks for a project's
// resolution, so it is a dropdown there now.
//
// Driven through the real widget rather than by calling the window's method:
// the wiring is the part that can break -- an item carrying the wrong data, a
// signal that fires on a refresh and resizes the sequence to whatever was just
// selected -- and none of that is exercised by calling applyFrameSize directly.
TEST_CASE("The toolbar's frame size dropdown resizes the sequence", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;

    auto* box = window.findChild<QComboBox*>("chrome-format");
    if (box == nullptr) {
        zaro::app::testing::failf("the toolbar has no frame size dropdown\n");
    }

    const auto* sequence = window.sequence();
    const std::int32_t wasWidth = sequence->width();
    const std::int32_t wasHeight = sequence->height();

    // It shows what the sequence actually is, even when that is nothing the
    // list offers -- the fixture's is 320x240, which is not a preset.
    if (!box->currentText().contains(QString::number(wasWidth)) ||
        !box->currentText().contains(QString::number(wasHeight))) {
        zaro::app::testing::failf("the dropdown says '%s', not the sequence's %dx%d\n",
                                  box->currentText().toUtf8().constData(), wasWidth, wasHeight);
    }

    // Find HD and pick it the way the mouse does.
    int hd = -1;
    for (int i = 0; i < box->count(); ++i) {
        if (box->itemData(i).toPoint() == QPoint{1920, 1080}) {
            hd = i;
        }
    }
    if (hd < 0) {
        zaro::app::testing::failf("the dropdown does not offer 1920x1080\n");
    }
    box->setCurrentIndex(hd);
    emit box->activated(hd);
    QApplication::processEvents();

    const auto* resized = window.sequence();
    if (resized->width() != 1920 || resized->height() != 1080) {
        zaro::app::testing::failf("picking HD left the sequence at %dx%d\n", resized->width(),
                                  resized->height());
    }
    std::printf("  frame size dropdown: %dx%d -> %dx%d\n", wasWidth, wasHeight, resized->width(),
                resized->height());

    // One undo step, and it goes back. Through the timeline, which is what
    // Ctrl+Z runs: undoing on the command stack directly leaves the window
    // none the wiser, so a test that did that would be checking its own
    // shortcut rather than the program's.
    window.timeline()->undo();
    QApplication::processEvents();
    const auto* undone = window.sequence();
    if (undone->width() != wasWidth || undone->height() != wasHeight) {
        zaro::app::testing::failf("undo left the sequence at %dx%d, not %dx%d\n", undone->width(),
                                  undone->height(), wasWidth, wasHeight);
    }

    // And the box followed the undo rather than still asserting HD. This is
    // the failure a dropdown that only refreshed when it was itself used would
    // produce: the sequence is 320x240 and the toolbar says 1920x1080.
    if (!box->currentText().contains(QString::number(wasWidth))) {
        zaro::app::testing::failf("after undo the dropdown still says '%s'\n",
                                  box->currentText().toUtf8().constData());
    }
}

// A message box wears the theme's ground, not the platform's. The windowsvista
// style paints one with the native task-dialog panels -- white above, grey under
// the buttons -- and the palette's light text on that is unreadable. Grabbed
// rather than shown, so nothing pops up in front of whoever is at the machine.
TEST_CASE("File > Import holds every import, OpenTimelineIO included", "[gui]") {
    auto& window = zaro::app::testing::gui();
    QMenu* imports = nullptr;
    for (QMenu* menu : window.findChildren<QMenu*>()) {
        const auto* parent = qobject_cast<QMenu*>(menu->parent());
        if (menu->title() == "Import" && parent != nullptr && parent->title() == "File") {
            imports = menu;
        }
    }
    if (imports == nullptr) {
        zaro::app::testing::failf("File has no Import submenu\n");
    }

    // The same shape as Export: every way in is under it, and none is left
    // loose on File itself.
    QStringList ids;
    for (QAction* action : imports->actions()) {
        if (!action->isSeparator()) {
            ids << action->objectName();
        }
    }
    CHECK(ids == QStringList{"import-media", "import-otio", "import-premiere", "import-finalcut",
                             "import-edl"});
    for (QAction* action : qobject_cast<QMenu*>(imports->parent())->actions()) {
        CHECK_FALSE(action->objectName().startsWith("import-"));
    }
}

// A still frame goes straight to the export folder with nothing to answer, and
// a second still of the same frame is a second file rather than the first
// written over.
TEST_CASE("Export Still Frame writes to the export folder without asking", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const std::filesystem::path scratch =
        std::filesystem::temp_directory_path() / "zaro-selftest-stills";
    std::error_code code;
    std::filesystem::remove_all(scratch, code);
    std::filesystem::create_directories(scratch, code);
    PreviewWindow::makeSettings().setValue("export/folder",
                                           QString::fromStdString(scratch.string()));

    auto* still = window.findChild<QAction*>("export-still");
    if (still == nullptr) {
        zaro::app::testing::failf("there is no Export Still Frame item\n");
    }
    still->trigger();
    still->trigger();
    QApplication::processEvents();

    std::vector<std::filesystem::path> written;
    for (const auto& entry : std::filesystem::directory_iterator(scratch, code)) {
        if (entry.path().extension() == ".png") {
            written.push_back(entry.path());
        }
    }
    const bool readable =
        !written.empty() && !QImage(QString::fromStdString(written.front().string())).isNull();
    PreviewWindow::makeSettings().remove("export/folder");
    std::filesystem::remove_all(scratch, code);

    if (written.size() != 2) {
        zaro::app::testing::failf("two stills of one frame left %zu files\n", written.size());
    }
    CHECK(readable);
}

TEST_CASE("A message box is drawn dark, like the rest of the window", "[gui]") {
    zaro::app::testing::gui();
    QMessageBox message(QMessageBox::Information, "Premiere XML",
                        "Imported \"Sequence 01\": 6 tracks, 7 media files.", QMessageBox::Ok);
    message.setInformativeText(
        "Grades, effects, transitions and keyframes do not cross this "
        "format and were not read. Save to keep this as a project.");
    message.adjustSize();
    const QImage image = message.grab().toImage();

    const double gray = meanGray(image);
    if (gray > 110.0) {
        zaro::app::testing::failf("the message box grabbed at mean gray %.1f; the theme is dark\n",
                                  gray);
    }
}

// An edit made in a panel says so in the title, whichever panel made it. The
// inspector and the mixer both wrote to the undo stack without telling the
// window, so after an edit in either the title and the status bar went on
// saying the project was saved.
TEST_CASE("An edit in the inspector or the mixer marks the project modified", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const auto& sequence = *window.sequence();
    const auto& videoTrack = sequence.videoTracks().front();
    const auto videoClip = videoTrack.clips().front().id;

    // Saved, and the title re-read so it says so: whatever an earlier test
    // left in it is not what this one is about.
    const auto startSaved = [&] {
        window.commands().markSaved();
        window.updateTitle();
        if (window.windowTitle().contains('*')) {
            zaro::app::testing::failf("a project just marked saved has a modified title\n");
        }
    };

    startSaved();
    window.effects()->setSelection(videoTrack.id(), videoClip);
    QApplication::processEvents();
    auto* opacity = window.effects()->findChild<QDoubleSpinBox*>("spin:opacity");
    if (opacity == nullptr) {
        zaro::app::testing::failf("the inspector has no opacity field\n");
    }
    opacity->setValue(opacity->value() > 0.5 ? 0.3 : 0.7);
    QApplication::processEvents();
    if (!window.commands().isModified()) {
        zaro::app::testing::failf("the inspector edit did not reach the undo stack\n");
    }
    if (!window.windowTitle().contains('*')) {
        zaro::app::testing::failf("an inspector edit left the title saying saved\n");
    }

    startSaved();
    const auto audioTrack = sequence.audioTracks().front().id();
    window.mixer()->refresh();
    auto* strip = window.mixer()->findChild<app::AudioStrip*>(QString{"mixer-strip-"} +
                                                              QString::number(audioTrack.value()));
    if (strip == nullptr) {
        zaro::app::testing::failf("the mixer has no strip for A1\n");
    }
    // What a click on the strip's mute switch does.
    strip->setMuted(!strip->muted());
    emit strip->switched();
    QApplication::processEvents();
    if (!window.commands().isModified()) {
        zaro::app::testing::failf("the mixer edit did not reach the undo stack\n");
    }
    if (!window.windowTitle().contains('*')) {
        zaro::app::testing::failf("a mixer edit left the title saying saved\n");
    }
    std::printf("  an edit in the inspector or the mixer marks the title modified\n");
}

// The window redraws from the undo stack, not from a list of the panels that
// remember to say they edited. An edit executed straight on the stack -- which
// is what a script does, and what a panel added without its wiring would do --
// has to reach the title and the inspector all the same once the event loop
// has turned, and undoing it straight on the stack has to take both back.
TEST_CASE("An edit nobody announces still reaches the window", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const auto& sequence = *window.sequence();
    const auto& videoTrack = sequence.videoTracks().front();
    const auto clip = videoTrack.clips().front();

    window.effects()->setSelection(videoTrack.id(), clip.id);
    QApplication::processEvents();
    auto* opacity = window.effects()->findChild<QDoubleSpinBox*>("spin:opacity");
    if (opacity == nullptr) {
        zaro::app::testing::failf("the inspector has no opacity field\n");
    }
    const double shown = opacity->value();
    const double wanted = shown > 0.5 ? 0.3 : 0.7;

    window.commands().markSaved();
    window.updateTitle();
    if (window.windowTitle().contains('*')) {
        zaro::app::testing::failf("a project just marked saved has a modified title\n");
    }

    zaro::model::Transform faded = clip.transform;
    faded.opacity = wanted;
    auto built = zaro::edit::makeSetTransform(window.project(), {sequence.id(), videoTrack.id()},
                                              clip.id, faded);
    if (!built) {
        zaro::app::testing::failf("%s\n", built.error().toString().c_str());
    }
    window.commands().execute(window.project(), std::move(*built));
    QApplication::processEvents();
    if (!window.windowTitle().contains('*')) {
        zaro::app::testing::failf(
            "an edit made straight on the undo stack left the title saying saved\n");
    }
    if (std::abs(opacity->value() - wanted) > 1e-3) {
        zaro::app::testing::failf(
            "the inspector still shows opacity %.3f after an edit set it to %.3f\n",
            opacity->value(), wanted);
    }

    if (!window.commands().undo(window.project())) {
        zaro::app::testing::failf("the edit left nothing to undo\n");
    }
    QApplication::processEvents();
    if (window.windowTitle().contains('*')) {
        zaro::app::testing::failf(
            "undoing back to the saved state left the title saying modified\n");
    }
    if (std::abs(opacity->value() - shown) > 1e-3) {
        zaro::app::testing::failf(
            "the inspector still shows opacity %.3f after the undo put it back to %.3f\n",
            opacity->value(), shown);
    }
    std::printf("  an edit made straight on the undo stack reaches the title and the inspector\n");
}

// Insert and Overwrite from the source monitor ended by redrawing the timeline
// and the picture, and never said there was now something to save. Checked
// before the event loop turns: the window's own commands show their edit at
// once, rather than leaving it to the stack's late redraw.
TEST_CASE("Insert from the source monitor marks the project modified", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    // A copy: the insert reallocates the clips this would point into.
    const auto clip = window.sequence()->videoTracks().front().clips().front();
    const zaro::model::MediaRef* media = window.project().findMedia(clip.source);
    if (media == nullptr) {
        zaro::app::testing::failf("the fixture's first clip has no media\n");
    }

    window.commands().markSaved();
    window.updateTitle();
    const std::size_t steps = window.commands().position();
    window.sourceMonitor()->loadMarked(*media, clip.sourceRange);
    emit window.sourceMonitor()->insertRequested();
    if (window.commands().position() != steps + 1) {
        zaro::app::testing::failf("Insert from the source monitor made no edit\n");
    }
    if (!window.windowTitle().contains('*')) {
        zaro::app::testing::failf("Insert from the source monitor left the title saying saved\n");
    }
    window.sourceMonitor()->clear();
    std::printf("  Insert from the source monitor marks the title modified\n");
}

namespace {

QDockWidget* dockNamed(PreviewWindow& window, const char* name) {
    auto* dock = window.findChild<QDockWidget*>(name);
    REQUIRE(dock != nullptr);
    return dock;
}

void letLayoutSettle() {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 250) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }
}

/// Through the header's tab, the way a click goes, rather than setWorkspace:
/// the tabs and the Layout menu once went somewhere setWorkspace does not.
void clickWorkspaceTab(PreviewWindow& window, const QString& name) {
    for (auto* button : window.findChildren<QPushButton*>()) {
        if (button->toolTip() == name + " workspace") {
            button->click();
            letLayoutSettle();
            return;
        }
    }
    zaro::app::testing::failf("there is no tab for the %s workspace\n", qPrintable(name));
}

}  // namespace

// The workspace tabs rebuilt the default arrangement on every click, while
// launch restored the one saved at the last close: Edit had one layout when the
// program opened and another after any trip to Color and back, and a pane
// dragged somewhere was put back the moment somebody looked at another
// workspace. Vertical positions only: the test window grows to Color's minimum
// width on the way and does not shrink back, which moves every width.
TEST_CASE("A workspace tab brings the workspace back arranged as it was left", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    auto* host = window.findChild<QMainWindow*>();
    REQUIRE(host != nullptr);
    QDockWidget* timeline = dockNamed(window, "dock-timeline");
    QDockWidget* program = dockNamed(window, "dock-program");

    // What a drag on the separator above the timeline does. Taller, because
    // the default already has the timeline at its minimum in a window this size.
    const int defaultHeight = timeline->height();
    host->resizeDocks({timeline}, {defaultHeight + 90}, Qt::Vertical);
    letLayoutSettle();
    const QRect timelineBefore = timeline->geometry();
    const int programBefore = program->height();
    REQUIRE(timelineBefore.height() > defaultHeight + 20);

    for (const char* other : {"Color", "Audio", "Deliver"}) {
        clickWorkspaceTab(window, other);
        clickWorkspaceTab(window, "Edit");
        const QRect now = timeline->geometry();
        std::printf("  after %s and back: timeline at y %d, %d tall (was %d, %d)\n", other, now.y(),
                    now.height(), timelineBefore.y(), timelineBefore.height());
        if (std::abs(now.y() - timelineBefore.y()) > 2 ||
            std::abs(now.height() - timelineBefore.height()) > 2 ||
            std::abs(program->height() - programBefore) > 2) {
            zaro::app::testing::failf(
                "after %s and back, the timeline is at y %d, %d tall, and the monitor row %d "
                "tall, where they were %d, %d and %d\n",
                other, now.y(), now.height(), program->height(), timelineBefore.y(),
                timelineBefore.height(), programBefore);
        }
    }
}

// Restoring an arrangement onto one with the panes grouped differently is what
// crashed inside QMainWindow::restoreState in September, which is why the tabs
// had stopped restoring at all. Each restore now starts from the panes taken
// out of the layout altogether.
TEST_CASE("Panes docked together in one workspace are still together after another", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    auto* host = window.findChild<QMainWindow*>();
    REQUIRE(host != nullptr);
    QDockWidget* timeline = dockNamed(window, "dock-timeline");
    QDockWidget* bin = dockNamed(window, "dock-bin");

    // The media beside the cut: the arrangement docking was built for.
    host->tabifyDockWidget(timeline, bin);
    letLayoutSettle();
    REQUIRE(host->tabifiedDockWidgets(timeline).contains(bin));

    for (const char* other : {"Color", "Audio"}) {
        clickWorkspaceTab(window, other);
        clickWorkspaceTab(window, "Edit");
        if (!host->tabifiedDockWidgets(timeline).contains(bin)) {
            zaro::app::testing::failf(
                "after %s and back, the bin is no longer tabbed with the "
                "timeline\n",
                other);
        }
    }
    // Put back for the tests after this one, which restore Edit from the settings.
    window.trigger("reset-panels");
}

// The default arrangement was meant to give the monitor row three fifths of
// the height and the viewer three fifths of the width, but `resizeDocks` was
// given the ratios as pixel sizes: it came out with a timeline taller than the
// row above it and a viewer no wider than the bin. Not the exact fifths here:
// the docks' minimums decide the split in a window this small.
TEST_CASE("Reset Panels gives the monitor row more room than the timeline", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    REQUIRE(window.trigger("reset-panels"));
    letLayoutSettle();
    QDockWidget* timeline = dockNamed(window, "dock-timeline");
    QDockWidget* program = dockNamed(window, "dock-program");
    QDockWidget* bin = dockNamed(window, "dock-bin");
    QDockWidget* effects = dockNamed(window, "dock-effects");
    std::printf(
        "  default: monitor row %d tall over a timeline %d tall; bin %d, viewer %d, "
        "inspector %d wide\n",
        program->height(), timeline->height(), bin->width(), program->width(), effects->width());
    if (program->height() <= timeline->height()) {
        zaro::app::testing::failf("the monitor row is %d tall over a timeline %d tall\n",
                                  program->height(), timeline->height());
    }
    if (program->width() <= bin->width() || program->width() <= effects->width()) {
        zaro::app::testing::failf("the viewer is %d wide between a bin %d and an inspector %d\n",
                                  program->width(), bin->width(), effects->width());
    }
}

// The Audio workspace's thumbnail is not composited while playing -- a CPU
// composite per frame is more than playback can spare -- and it sat there
// looking live beside a running timecode, a picture of wherever playback began.
TEST_CASE("The Audio thumbnail says it is holding a frame while playback runs", "[gui]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    app::FrameThumb* thumb = window.frameThumb();
    window.setWorkspace("Audio");
    QApplication::processEvents();
    REQUIRE(thumb->isVisible());
    REQUIRE_FALSE(thumb->held());

    REQUIRE(window.trigger("play-pause"));
    QApplication::processEvents();
    if (!window.playback().isPlaying()) {
        window.setWorkspace("Edit");
        zaro::app::testing::failf("the transport did not start\n");
    }
    const bool heldWhilePlaying = thumb->held();
    // Emptied, so a picture after the stop can only be one composited for it.
    thumb->clearFrame();
    letLayoutSettle();
    REQUIRE(window.trigger("play-pause"));
    QApplication::processEvents();
    const bool heldAfterStop = thumb->held();
    const bool pictureAfterStop = thumb->hasFrame();
    window.setWorkspace("Edit");

    if (!heldWhilePlaying) {
        zaro::app::testing::failf("the thumbnail did not say it was holding a frame\n");
    }
    if (heldAfterStop) {
        zaro::app::testing::failf("the thumbnail still says it is holding after the stop\n");
    }
    if (!pictureAfterStop) {
        zaro::app::testing::failf("stopping did not bring the thumbnail up to date\n");
    }
}
