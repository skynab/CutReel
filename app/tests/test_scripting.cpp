// Scripts reaching the open project over the editor's socket.
//
// The catalogue itself is tested headlessly in core/tests/script. What only a
// window can show is the wiring: that the menu item starts the server, that a
// script's edits land in this window's undo history, that a transaction is one
// step there, and that the window stops taking hand edits while one is open.

#include <QApplication>
#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMessageBox>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "../ScriptServer.h"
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
