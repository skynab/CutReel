#include "ScriptServer.h"

#include <QLocalServer>
#include <QLocalSocket>
#include <QMetaObject>
#include <QtGlobal>
#include <cstdint>
#include <string>
#include <string_view>

#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/script/FFmpegRenderer.h"

namespace zaro::app {
namespace {

/// A line longer than this is not a script talking but something that will
/// not stop, and holding it all in memory waiting for a newline is how it
/// would take the editor down with it.
constexpr qsizetype kLongestRequest = 16 * 1024 * 1024;

/// What a second script is told before it is turned away. One at a time: two
/// would share one undo history, and one's transaction would gather the
/// other's edits.
constexpr std::string_view kAlreadyConnected =
    R"({"jsonrpc":"2.0","id":null,"error":{"code":-32000,)"
    R"("message":"another script is already connected to this editor",)"
    R"("data":{"code":"invalid-state"}}})"
    "\n";

/// Whether a live server already answers at `name`. On Unix a socket file
/// outlives a CutReel that crashed and refuses the name to the next one; it can
/// be cleared, but only when nothing is listening there -- removing a live one
/// would quietly take its scripts away from the editor that has them.
bool somethingAnswers(const QString& name) {
    QLocalSocket probe;
    probe.connectToServer(name);
    const bool answered = probe.waitForConnected(250);
    probe.abort();
    return answered;
}

/// Where a bare name is listened at. On Linux the temporary folder is /tmp,
/// which every account on the machine shares, so another one could take the
/// name first; the runtime folder is this account's alone. Windows pipes and
/// macOS's per-user temporary folder need no help.
QString resolvedName(const QString& name) {
#ifdef Q_OS_LINUX
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty() && !name.startsWith('/')) {
        return runtime + '/' + name;
    }
#endif
    return name;
}

}  // namespace

QString ScriptServer::defaultName() {
    const QString named = qEnvironmentVariable("CUTREEL_SOCKET");
    return named.isEmpty() ? QStringLiteral("cutreel-scripts") : named;
}

ScriptServer::ScriptServer(model::Project& project, edit::CommandStack& commands, QObject* parent)
    : QObject{parent}, project_{project}, commands_{commands} {}

ScriptServer::~ScriptServer() {
    // Quietly: the window is going away, and nobody is left to tell. What a
    // script had open is still undone, so an autosave on the way out does not
    // keep half of it. A render it had running is stopped, and what it had
    // written is removed.
    if (session_ != nullptr) {
        session_->abortTransaction();
        session_.reset();
    }
}

void ScriptServer::setActionRunner(script::ActionRunner run) {
    actions_ = std::move(run);
}

Status ScriptServer::setListening(bool on, const QString& name) {
    if (!on) {
        disconnectScript();
        if (server_ != nullptr) {
            server_->close();
            delete server_;
            server_ = nullptr;
        }
        return {};
    }
    if (server_ != nullptr) {
        return {};
    }
    auto* server = new QLocalServer{this};
    // This account and no other: the pipe's access list on Windows, the
    // socket file's permissions elsewhere.
    server->setSocketOptions(QLocalServer::UserAccessOption);
    const QString where = resolvedName(name);
    bool listening = server->listen(where);
    if (!listening && server->serverError() == QAbstractSocket::AddressInUseError &&
        !somethingAnswers(where)) {
        QLocalServer::removeServer(where);
        listening = server->listen(where);
    }
    if (!listening) {
        const std::string why = server->errorString().toStdString();
        delete server;
        return Error{ErrorCode::Io,
                     "scripts cannot connect at " + where.toStdString() + ": " + why};
    }
    connect(server, &QLocalServer::newConnection, this, &ScriptServer::accept);
    server_ = server;
    return {};
}

bool ScriptServer::isListening() const {
    return server_ != nullptr && server_->isListening();
}

QString ScriptServer::fullServerName() const {
    return server_ != nullptr ? server_->fullServerName() : QString{};
}

bool ScriptServer::inTransaction() const {
    return session_ != nullptr && session_->inTransaction();
}

ScriptServer::Seen ScriptServer::seen() const {
    return Seen{session_ != nullptr ? session_->edits() : 0, project_.media().size(),
                project_.sequences().size(), inTransaction()};
}

void ScriptServer::announce(const Seen& before, const Seen& after) {
    if (after.edits != before.edits) {
        emit edited(after.media != before.media, after.sequences != before.sequences);
    }
    if (after.transaction != before.transaction) {
        emit transactionChanged(after.transaction);
    }
}

void ScriptServer::accept() {
    while (QLocalSocket* incoming = server_->nextPendingConnection()) {
        if (socket_ != nullptr) {
            incoming->write(kAlreadyConnected.data(),
                            static_cast<qint64>(kAlreadyConnected.size()));
            connect(incoming, &QLocalSocket::disconnected, incoming, &QObject::deleteLater);
            // Waits for the refusal to be written before it closes.
            incoming->disconnectFromServer();
            continue;
        }
        socket_ = incoming;
        session_ = std::make_unique<script::Session>(
            project_, commands_,
            [](const std::string& path) { return platform::ffmpeg::probe(path); });
        // A render's thread says it has something to tell; the telling is
        // done here, on this one. Posted rather than called: a call that
        // arrives after this script has gone finds nothing of its to send.
        session_->setRenderer(script::ffmpegRenderer(), [this] {
            QMetaObject::invokeMethod(this, &ScriptServer::sendNotifications, Qt::QueuedConnection);
        });
        if (actions_) {
            session_->setActions(actions_);
        }
        connect(socket_, &QLocalSocket::readyRead, this, &ScriptServer::readRequests);
        connect(socket_, &QLocalSocket::disconnected, this, &ScriptServer::dropScript);
        emit scriptChanged(true);
        readRequests();
    }
}

void ScriptServer::readRequests() {
    // Once at a time. Telling the window about an edit can open a dialog, and
    // a dialog runs the event loop, which would come straight back here in
    // the middle of the lines being worked through.
    if (reading_) {
        return;
    }
    reading_ = true;
    while (socket_ != nullptr && session_ != nullptr) {
        pending_.append(socket_->readAll());
        qsizetype newline = 0;
        while (session_ != nullptr && (newline = pending_.indexOf('\n')) >= 0) {
            QByteArray line = pending_.left(newline);
            pending_.remove(0, newline + 1);
            if (line.endsWith('\r')) {
                line.chop(1);
            }
            if (line.trimmed().isEmpty()) {
                continue;
            }
            const Seen before = seen();
            std::string reply = session_->handle(
                std::string_view{line.constData(), static_cast<std::size_t>(line.size())});
            if (!reply.empty() && socket_ != nullptr) {
                reply.push_back('\n');
                socket_->write(reply.data(), static_cast<qint64>(reply.size()));
            }
            sendNotifications();
            announce(before, seen());
        }
        if (pending_.size() > kLongestRequest) {
            dropScript();
            break;
        }
        if (socket_ == nullptr || socket_->bytesAvailable() == 0) {
            break;
        }
    }
    reading_ = false;
}

void ScriptServer::sendNotifications() {
    if (session_ == nullptr) {
        return;
    }
    for (std::string& line : session_->takeNotifications()) {
        if (socket_ == nullptr) {
            return;
        }
        line.push_back('\n');
        socket_->write(line.data(), static_cast<qint64>(line.size()));
    }
}

void ScriptServer::abortTransaction() {
    if (!inTransaction()) {
        return;
    }
    const Seen before = seen();
    session_->abortTransaction();
    announce(before, seen());
}

void ScriptServer::disconnectScript() {
    dropScript();
}

void ScriptServer::dropScript() {
    if (session_ == nullptr) {
        return;
    }
    const Seen before = seen();
    // A script that goes away mid-transaction has not finished what it
    // started, and half of it is not something anybody asked to keep.
    session_->abortTransaction();
    const Seen after = seen();
    session_.reset();
    if (socket_ != nullptr) {
        socket_->disconnect(this);
        socket_->abort();
        socket_->deleteLater();
        socket_ = nullptr;
    }
    pending_.clear();
    announce(before, Seen{after.edits, after.media, after.sequences, false});
    emit scriptChanged(false);
}

}  // namespace zaro::app
