// Scripts reaching the open project: the method catalogue on a local socket.
//
// The same `script::Session` the headless tool uses, with the window's project
// and undo history behind it, so a scripted edit lands in the History panel
// beside the hand edits and is undone the same way. Off until somebody turns
// it on, local only, and open to this user's account alone. See ADR-015.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "zaro/core/Error.h"
#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/model/Project.h"
#include "zaro/script/Session.h"

class QLocalServer;
class QLocalSocket;

namespace zaro::app {

class ScriptServer : public QObject {
    Q_OBJECT

public:
    /// What scripts connect to unless `CUTREEL_SOCKET` names something else: a
    /// named pipe on Windows, a socket in the account's runtime folder on
    /// Linux and in the temporary folder on macOS. The Python client looks in
    /// the same places.
    static QString defaultName();

    ScriptServer(model::Project& project, edit::CommandStack& commands, QObject* parent = nullptr);
    ~ScriptServer() override;

    /// How scripts reach the window: its actions, its playhead and its
    /// selection. Given to every script that connects from now on; without
    /// it, scripts are told the editor has none of them.
    void setEditor(script::Editor editor);

    /// Start listening for a script, or stop and drop the one connected.
    ///
    /// Starting fails when another program -- another CutReel, usually --
    /// already has the name.
    Status setListening(bool on, const QString& name = defaultName());
    [[nodiscard]] bool isListening() const;
    /// Where a script connects, in the form its platform names it.
    [[nodiscard]] QString fullServerName() const;

    [[nodiscard]] bool hasScript() const noexcept { return session_ != nullptr; }
    [[nodiscard]] bool inTransaction() const;

    /// Undo the connected script's open transaction: the person at the editor
    /// has called it off. The script hears about it when it next commits.
    void abortTransaction();
    /// Drop the connected script, undoing whatever transaction it had open.
    /// For when the project it was editing is about to be replaced.
    void disconnectScript();

signals:
    /// A request changed the project. `mediaChanged` when the set of media
    /// files did, which the window has to reopen its sources for;
    /// `sequencesChanged` when the set of sequences did, which the bin lists.
    void edited(bool mediaChanged, bool sequencesChanged);
    /// A transaction opened or closed. While one is open the window stops
    /// taking edits by hand: they would land inside the script's undo step,
    /// and an abort would take them away.
    void transactionChanged(bool open);
    void scriptChanged(bool connected);

private:
    /// What the window is told about, read before and after each request.
    struct Seen {
        std::uint64_t edits{0};
        std::size_t media{0};
        std::size_t sequences{0};
        bool transaction{false};
    };
    [[nodiscard]] Seen seen() const;
    void announce(const Seen& before, const Seen& after);

    void accept();
    void readRequests();
    void dropScript();
    /// Write what the session has to say unasked: a render's progress and
    /// its end. On this thread, after any reply, so a render is never heard
    /// of before the reply that started it.
    void sendNotifications();

    model::Project& project_;
    edit::CommandStack& commands_;
    QLocalServer* server_{nullptr};
    QLocalSocket* socket_{nullptr};
    script::Editor editor_;
    std::unique_ptr<script::Session> session_;
    QByteArray pending_;
    bool reading_{false};
};

}  // namespace zaro::app
