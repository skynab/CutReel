// Scripts reaching the open project over the editor's socket.
//
// The catalogue itself is tested headlessly in core/tests/script. What only a
// window can show is the wiring: that the menu item starts the server, that a
// script's edits land in this window's undo history, that a transaction is one
// step there, and that the window stops taking hand edits while one is open.

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QDialog>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMessageBox>
#include <QSet>
#include <QSignalBlocker>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../ScriptServer.h"
#include "../TimelineWidget.h"
#include "GuiFixture.h"

using zaro::app::testing::failf;

namespace {

/// Let the event loop run until `done` says so, or five seconds pass. The
/// server answers on this thread, so a script here cannot simply block on its
/// socket: nothing would ever be read.
bool pumpUntil(const std::function<bool()>& done) {
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        if (clock.elapsed() > 5000) {
            return false;
        }
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
}

/// A script, as the editor sees one: a socket, one request a line.
class Script {
public:
    explicit Script(const QString& name) {
        socket_.connectToServer(name);
        if (!pumpUntil([this] { return socket_.state() == QLocalSocket::ConnectedState; })) {
            failf("a script could not connect to %s\n", name.toStdString().c_str());
        }
    }

    QJsonObject call(const QString& method, const QJsonObject& params = {}) {
        QJsonObject request{{"jsonrpc", "2.0"}, {"id", ++next_}, {"method", method}};
        if (!params.isEmpty()) {
            request.insert("params", params);
        }
        socket_.write(QJsonDocument{request}.toJson(QJsonDocument::Compact) + "\n");
        socket_.flush();
        return reply();
    }

    /// The next line the editor sent.
    QJsonObject reply() {
        if (!pumpUntil([this] { return socket_.canReadLine(); })) {
            failf("the editor did not answer\n");
        }
        return QJsonDocument::fromJson(socket_.readLine()).object();
    }

    /// The result, failing the test if there was none.
    QJsonObject ok(const QString& method, const QJsonObject& params = {}) {
        const QJsonObject answer = call(method, params);
        if (!answer.contains("result")) {
            failf("%s was refused: %s\n", method.toStdString().c_str(),
                  QJsonDocument{answer}.toJson(QJsonDocument::Compact).constData());
        }
        return answer.value("result").toObject();
    }

    void close() { socket_.disconnectFromServer(); }

private:
    QLocalSocket socket_;
    int next_{0};
};

QString errorCode(const QJsonObject& answer) {
    return answer.value("error").toObject().value("data").toObject().value("code").toString();
}

/// Whether the notice that a script is busy is up.
bool busyShown(const zaro::app::PreviewWindow& window) {
    for (const QMessageBox* box : window.findChildren<QMessageBox*>()) {
        if (box->windowTitle() == "Script" && box->isVisible()) {
            return true;
        }
    }
    return false;
}

QJsonObject frameAt(std::int64_t frames, const QString& rate) {
    return QJsonObject{{"frames", static_cast<qint64>(frames)}, {"rate", rate}};
}

}  // namespace

TEST_CASE("A script edits the open project, and its transaction undoes as one step",
          "[gui][scripts]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    auto* scripts = window.scripts();

    // A name of its own: a CutReel open on the same machine, allowing scripts,
    // must not be the one that answers this test.
    const QString name =
        QStringLiteral("cutreel-scripts-test-%1").arg(QCoreApplication::applicationPid());
    qputenv("CUTREEL_SOCKET", name.toUtf8());
    struct Off {
        zaro::app::ScriptServer* scripts;
        ~Off() {
            static_cast<void>(scripts->setListening(false));
            qunsetenv("CUTREEL_SOCKET");
        }
    } const off{scripts};

    // Off until somebody turns it on, from the menu.
    if (scripts->isListening()) {
        failf("the editor was listening for scripts before anyone allowed it\n");
    }
    if (!window.trigger("allow-scripts") || !scripts->isListening()) {
        failf("allowing scripts did not start the server\n");
    }

    const auto& sequence = *window.sequence();
    const QString sequenceId = QStringLiteral("sequence-%1").arg(sequence.id().value());
    const QString rate = QString::fromStdString(sequence.frameRate().toString());
    const QString audioTrack =
        QStringLiteral("track-%1").arg(sequence.audioTracks().front().id().value());
    const std::int64_t end = sequence.duration().frames();
    const std::size_t markers = sequence.markers().size();
    const std::size_t media = window.project().media().size();
    const std::size_t position = window.commands().position();
    window.commands().markSaved();
    window.updateTitle();

    Script script{scripts->fullServerName()};

    // An import, a marker and a clip: a project edit and two sequence edits,
    // which no merge combines -- and still one step.
    script.ok("transaction.begin");
    if (!busyShown(window)) {
        failf("nothing said a script was busy while its transaction was open\n");
    }
    const QString imported =
        script
            .ok("media.import", {{"path", QString::fromStdString(
                                              zaro::app::testing::mediaFixture("tone_48k.wav"))}})
            .value("id")
            .toString();
    script.ok("markers.add",
              {{"sequence", sequenceId}, {"at", frameAt(10, rate)}, {"name", "From a script"}});
    script.ok("clips.place", {{"sequence", sequenceId},
                              {"track", audioTrack},
                              {"media", imported},
                              {"at", frameAt(end, rate)},
                              {"duration", frameAt(25, rate)}});
    script.ok("transaction.commit");

    if (busyShown(window)) {
        failf("the busy notice stayed up after the transaction was committed\n");
    }
    if (window.commands().position() != position + 1) {
        failf("the transaction made %zu undo steps, not one\n",
              window.commands().position() - position);
    }
    if (window.sequence()->markers().size() != markers + 1 ||
        window.project().media().size() != media + 1 ||
        window.sequence()->duration().frames() != end + 25) {
        failf("the script's edits did not all reach the open project\n");
    }
    if (!window.windowTitle().contains('*')) {
        failf("a scripted edit left the title saying saved\n");
    }

    // One undo, by the window's own command, takes back all three.
    if (!window.trigger("undo")) {
        failf("there is no undo command to trigger\n");
    }
    QApplication::processEvents();
    if (window.sequence()->markers().size() != markers ||
        window.project().media().size() != media || window.sequence()->duration().frames() != end) {
        failf("one undo did not take the whole transaction back\n");
    }

    // An edit with no media in it reaches the window too: nothing reopens the
    // sources this time, so only the timeline's refresh can say it changed.
    window.commands().markSaved();
    window.updateTitle();
    script.ok("markers.add", {{"sequence", sequenceId}, {"at", frameAt(15, rate)}});
    if (!window.windowTitle().contains('*')) {
        failf("a scripted marker left the title saying saved\n");
    }
    window.trigger("undo");
    QApplication::processEvents();

    // A script that goes away mid-transaction leaves nothing behind.
    script.ok("transaction.begin");
    script.ok("markers.add", {{"sequence", sequenceId}, {"at", frameAt(20, rate)}});
    script.close();
    if (!pumpUntil([&] { return !scripts->hasScript(); })) {
        failf("the editor did not notice the script going\n");
    }
    if (window.sequence()->markers().size() != markers) {
        failf("a script that left mid-transaction left its marker behind\n");
    }
    if (busyShown(window)) {
        failf("the busy notice stayed up after its script went\n");
    }

    // One script at a time, and the window keeps its own file.
    Script first{scripts->fullServerName()};
    Script second{scripts->fullServerName()};
    if (errorCode(second.reply()) != "invalid-state") {
        failf("a second script was not turned away\n");
    }
    if (errorCode(first.call("project.save", {{"path", "elsewhere.cutreel"}})) != "unsupported") {
        failf("a script was allowed to save the window's project\n");
    }
    first.ok("api.version");
    first.close();
    pumpUntil([&] { return !scripts->hasScript(); });

    // And off again, from the same menu item.
    window.trigger("allow-scripts");
    if (scripts->isListening()) {
        failf("turning scripts off left the server listening\n");
    }
    std::printf(
        "  scripts: one undo step for an import, a marker and a clip; a dropped "
        "transaction undone\n");
}

namespace {

/// The editor's socket for one test, turned on from the menu and off again
/// however the test leaves.
struct ScriptsOn {
    zaro::app::ScriptServer* scripts;
    explicit ScriptsOn(zaro::app::PreviewWindow& window) : scripts{window.scripts()} {
        const QString name =
            QStringLiteral("cutreel-scripts-test-%1").arg(QCoreApplication::applicationPid());
        qputenv("CUTREEL_SOCKET", name.toUtf8());
        if (!window.trigger("allow-scripts") || !scripts->isListening()) {
            failf("allowing scripts did not start the server\n");
        }
    }
    ~ScriptsOn() {
        static_cast<void>(scripts->setListening(false));
        if (QAction* item = zaro::app::testing::gui().findChild<QAction*>("allow-scripts")) {
            const QSignalBlocker quiet{item};
            item->setChecked(false);
        }
        qunsetenv("CUTREEL_SOCKET");
    }
    ScriptsOn(const ScriptsOn&) = delete;
    ScriptsOn& operator=(const ScriptsOn&) = delete;
};

/// Every window that came up while it was watching, by title, each closed as
/// soon as it was seen.
///
/// A modal dialog runs an event loop of its own, which this is called from
/// too: without it, an action that opened one would leave the test waiting on
/// a box nobody is there to close.
class WindowWatch {
public:
    WindowWatch() {
        for (QWidget* each : QApplication::topLevelWidgets()) {
            if (each->isVisible()) {
                already_.insert(each);
            }
        }
        QObject::connect(&timer_, &QTimer::timeout, [this] { look(); });
        timer_.start(5);
    }

    /// What came up since, after a last look.
    QStringList seen() {
        look();
        return seen_;
    }

private:
    void look() {
        for (QWidget* each : QApplication::topLevelWidgets()) {
            if (!each->isVisible() || already_.contains(each) ||
                QByteArray{each->metaObject()->className()} == "QTipLabel") {
                continue;
            }
            seen_ << QStringLiteral("%1 \"%2\"")
                         .arg(QString::fromLatin1(each->metaObject()->className()),
                              each->windowTitle());
            if (auto* dialog = qobject_cast<QDialog*>(each)) {
                dialog->reject();
            } else {
                each->close();
            }
        }
    }

    QSet<QWidget*> already_;
    QStringList seen_;
    QTimer timer_;
};

/// The editor's lines up to and including the render's last, for job `job`.
std::vector<QJsonObject> untilFinished(Script& script, const QString& job) {
    std::vector<QJsonObject> said;
    while (true) {
        const QJsonObject line = script.reply();
        said.push_back(line);
        if (line.value("method") == "render.finished" &&
            line.value("params").toObject().value("job") == job) {
            return said;
        }
    }
}

}  // namespace

TEST_CASE("A script runs the editor's actions, and none of them opens a window", "[gui][scripts]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const ScriptsOn listening{window};
    Script script{listening.scripts->fullServerName()};

    // What the actions below move, so the tests after this one find the
    // window as they expect it.
    auto* timeline = window.timeline();
    const zaro::time::RationalTime position = window.position();
    const double zoom = timeline->zoomFraction();
    const auto tool = timeline->tool();
    const bool snapping = timeline->snapEnabled();
    const auto checked = [&](const char* id) {
        const QAction* action = window.findChild<QAction*>(id);
        return action != nullptr && action->isChecked();
    };
    const bool comparing = checked("compare");
    const bool guides = checked("safe-guides");

    const QJsonObject listed = script.ok("actions.list");
    if (!listed.value("runnable").toBool()) {
        failf("the editor said it has no actions for a script to run\n");
    }

    // What an action would have said in a box comes back in the reply.
    if (comparing) {
        window.trigger("compare");
    }
    const QJsonArray said =
        script.ok("actions.run", {{"action", "match-shot"}}).value("messages").toArray();
    if (said.size() != 1 || said.at(0).toObject().value("title") != "Match") {
        failf("match-shot with no frame held did not say so to the script: %s\n",
              QJsonDocument{said}.toJson(QJsonDocument::Compact).constData());
    }

    // Every one a script may run, through the socket, as a keystroke would.
    // None may open anything: a script cannot answer a dialog, and the person
    // at the editor did not ask for one.
    int run = 0;
    for (const QJsonValue& each : listed.value("actions").toArray()) {
        const QString id = each.toObject().value("id").toString();
        WindowWatch watch;
        const QJsonObject answer = script.call("actions.run", {{"action", id}});
        const QStringList opened = watch.seen();
        if (!opened.isEmpty()) {
            failf("%s opened %s\n", id.toStdString().c_str(),
                  opened.join(", ").toStdString().c_str());
        }
        if (!answer.contains("result")) {
            failf("%s was refused: %s\n", id.toStdString().c_str(),
                  QJsonDocument{answer}.toJson(QJsonDocument::Compact).constData());
        }
        ++run;
    }

    // And what it may not run never reaches the window.
    if (errorCode(script.call("actions.run", {{"action", "undo"}})) != "unsupported" ||
        errorCode(script.call("actions.run", {{"action", "export-sequence"}})) != "unsupported") {
        failf("a script was let run an action that is not offered to scripts\n");
    }

    // Everything the actions did, taken back, and the window put as it was.
    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    timeline->afterExternalEdit();
    window.trigger("shuttle-stop");
    if (checked("compare") != comparing) {
        window.trigger("compare");
    }
    if (checked("safe-guides") != guides) {
        window.trigger("safe-guides");
    }
    timeline->setSnapEnabled(snapping);
    timeline->setTool(tool);
    timeline->setZoomFraction(zoom);
    window.setSourceShown(false);
    window.setPosition(position);
    QApplication::processEvents();

    // An action's edit inside a transaction is part of the script's step.
    const std::size_t markers = window.sequence()->markers().size();
    script.ok("transaction.begin");
    script.ok("actions.run", {{"action", "add-marker"}});
    if (window.sequence()->markers().size() != markers + 1) {
        failf("add-marker, run by a script, added no marker\n");
    }
    script.ok("transaction.abort");
    if (window.sequence()->markers().size() != markers) {
        failf("aborting a transaction left the marker an action added in it\n");
    }

    script.close();
    pumpUntil([&] { return !listening.scripts->hasScript(); });
    std::printf("  scripts: %d actions run, none opened a window\n", run);
}

TEST_CASE("A script renders from the editor, and a render it leaves is stopped", "[gui][scripts]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const ScriptsOn listening{window};

    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "zaro-selftest-script-render";
    zaro::app::testing::discard(folder);
    std::filesystem::create_directories(folder);
    const auto files = [&] {
        std::vector<std::string> out;
        for (const auto& each : std::filesystem::directory_iterator{folder}) {
            out.push_back(each.path().filename().string());
        }
        return out;
    };

    const auto& sequence = *window.sequence();
    const QString sequenceId = QStringLiteral("sequence-%1").arg(sequence.id().value());
    const QString rate = QString::fromStdString(sequence.frameRate().toString());
    if (sequence.duration().frames() < 20) {
        failf("the test sequence is too short to render a piece of\n");
    }

    {
        Script script{listening.scripts->fullServerName()};
        const QString target = QString::fromStdString((folder / "piece.mov").generic_string());
        const QJsonObject started = script.ok("render.start", {{"sequence", sequenceId},
                                                               {"path", target},
                                                               {"end", frameAt(10, rate)},
                                                               {"audio", false}});
        const QString job = started.value("job").toString();
        const std::vector<QJsonObject> said = untilFinished(script, job);
        const QJsonObject finished = said.back().value("params").toObject();
        if (finished.value("state") != "done") {
            failf("the render did not finish: %s\n",
                  QJsonDocument{finished}.toJson(QJsonDocument::Compact).constData());
        }
        if (said.size() < 2 || said.front().value("method") != "render.progress") {
            failf("the render said nothing of how it was going before it finished\n");
        }
        if (finished.value("framesEncoded").toInt() != 10 ||
            files() != std::vector<std::string>{"piece.mov"}) {
            failf("the render did not leave ten frames, alone, where it was asked to\n");
        }
        script.close();
        pumpUntil([&] { return !listening.scripts->hasScript(); });
    }

    // A script that goes while its render runs takes the render with it,
    // and what had been written goes too.
    {
        Script script{listening.scripts->fullServerName()};
        const QString target = QString::fromStdString((folder / "whole.mov").generic_string());
        script.ok("render.start", {{"sequence", sequenceId}, {"path", target}});
        if (script.reply().value("method") != "render.progress") {
            failf("the render said nothing once it had started\n");
        }
        script.close();
        if (!pumpUntil([&] { return !listening.scripts->hasScript(); })) {
            failf("the editor did not notice the script going\n");
        }
        if (files() != std::vector<std::string>{"piece.mov"}) {
            failf("a render whose script went left files behind\n");
        }
    }
    zaro::app::testing::discard(folder);
    std::printf("  scripts: a render over the socket; one left behind stopped\n");
}

TEST_CASE("A script puts the playhead and the selection where an action is to act",
          "[gui][scripts]") {
    auto& window = zaro::app::testing::gui();
    const zaro::app::testing::Rewind rewind;
    const ScriptsOn listening{window};
    Script script{listening.scripts->fullServerName()};
    auto* timeline = window.timeline();
    const zaro::time::RationalTime position = window.position();

    const auto& sequence = *window.sequence();
    const QString rate = QString::fromStdString(sequence.frameRate().toString());
    if (sequence.duration().frames() < 10) {
        failf("the test sequence is too short to put a playhead in\n");
    }

    // The playhead, then an action that acts at it.
    const QJsonObject moved = script.ok("editor.setPlayhead", {{"at", frameAt(7, rate)}});
    if (window.position().frames() != 7 ||
        moved.value("playhead").toObject().value("frames").toInt() != 7) {
        failf("editor.setPlayhead left the editor's playhead at frame %lld\n",
              static_cast<long long>(window.position().frames()));
    }
    const std::size_t markers = window.sequence()->markers().size();
    script.ok("actions.run", {{"action", "add-marker"}});
    const auto& after = window.sequence()->markers();
    const bool atSeven = std::any_of(after.begin(), after.end(), [](const auto& marker) {
        return marker.range.start().frames() == 7;
    });
    if (after.size() != markers + 1 || !atSeven) {
        failf("add-marker, after the script put the playhead at 7, did not mark frame 7\n");
    }

    // The selection, then an action that acts on it.
    const zaro::model::Track* track = nullptr;
    for (const auto& each : sequence.videoTracks()) {
        if (!each.clips().empty()) {
            track = &each;
            break;
        }
    }
    if (track == nullptr) {
        failf("the test sequence has no clip to select\n");
    }
    const zaro::model::ClipId clip = track->clips().front().id;
    const zaro::model::TrackId trackId = track->id();
    const QString clipId = QStringLiteral("clip-%1").arg(clip.value());
    const QJsonObject picked = script.ok("editor.select", {{"clips", QJsonArray{clipId}}});
    if (timeline->selection().size() != 1 || timeline->selection().front().clip != clip ||
        picked.value("selection").toArray() != QJsonArray{clipId}) {
        failf("editor.select did not leave exactly the clip it named selected\n");
    }
    // None named clears it, here while a clip is selected.
    script.ok("editor.select");
    if (!timeline->selection().empty() ||
        !script.ok("editor.describe").value("selection").toArray().isEmpty()) {
        failf("editor.select with no clips left something selected\n");
    }
    script.ok("editor.select", {{"clips", QJsonArray{clipId}}});
    script.ok("actions.run", {{"action", "delete-selected"}});
    if (window.sequence()->findTrack(trackId)->find(clip) != nullptr) {
        failf("delete-selected did not take away the clip the script selected\n");
    }

    while (window.commands().canUndo()) {
        window.commands().undo(window.project());
    }
    timeline->afterExternalEdit();
    window.setPosition(position);
    QApplication::processEvents();
    script.close();
    pumpUntil([&] { return !listening.scripts->hasScript(); });
    std::printf("  scripts: a marker at the script's playhead, its selection deleted\n");
}
