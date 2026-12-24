// Drives a project with a script, headless.
//
// Reads JSON-RPC 2.0 requests from stdin, one a line, and writes each reply to
// stdout as one line. What the requests can ask for is the method catalogue in
// zaro/script -- the contract a script is written against -- and nothing here
// adds to it: this is a way of carrying requests, as the app's socket is.
// Anything for a person to read goes to stderr, so stdout stays the protocol.
//
// A render is a job: it runs on a thread of its own and says how it is going
// in notifications, written to stdout between the replies. So stdin is read on
// a thread of its own too. A script waiting to hear that its render finished
// sends nothing meanwhile, and a loop blocked reading stdin would never get
// round to telling it.

#include <QCoreApplication>
#include <QGuiApplication>
#include <QtGlobal>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/io/ProjectIo.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"
#include "zaro/script/FFmpegRenderer.h"
#include "zaro/script/Session.h"

#include "Cli.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

void printUsage() {
    std::fputs(
        "usage: cutreel-script [project.cutreel] [options]\n"
        "\n"
        "Reads JSON-RPC 2.0 requests from stdin, one a line, and answers each on\n"
        "stdout. Call api.methods for the catalogue.\n"
        "\n"
        "  --new        start an empty project; it is written to the path given\n"
        "               only if the script saves it, or with --save\n"
        "  --save       when input ends and every render has finished, save the\n"
        "               project to its file -- only if every request and every\n"
        "               render succeeded\n"
        "  --contract   print the method catalogue's contract and exit\n"
        "  --version    print the version and exit\n",
        stderr);
}

/// What the main thread waits on: lines from stdin, and renders with
/// something to say.
struct Inbox {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::string> lines;
    bool ended{false};
    bool woken{false};
};

void writeLine(const std::string& line) {
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

void writeNotifications(zaro::script::Session& session) {
    for (const std::string& line : session.takeNotifications()) {
        writeLine(line);
    }
}

// Qt keeps the arguments it was made with for as long as it lives.
int qtArgc = 1;
char qtName[] = "cutreel-script";
char* qtArgv[] = {qtName, nullptr};

}  // namespace

int main(int argc, char** argv) {
    if (zaro::tools::handledVersion(argc, argv, "cutreel-script")) {
        return 0;
    }

    std::string path;
    bool fresh = false;
    bool saveAtEnd = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--contract") {
            std::fputs(zaro::script::contract().c_str(), stdout);
            return 0;
        }
        if (arg == "--new") {
            fresh = true;
        } else if (arg == "--save") {
            saveAtEnd = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if (!arg.empty() && arg.front() == '-') {
            std::fprintf(stderr, "cutreel-script: unknown option %s\n", arg.c_str());
            printUsage();
            return 2;
        } else if (path.empty()) {
            path = arg;
        } else {
            printUsage();
            return 2;
        }
    }
    if (saveAtEnd && path.empty()) {
        std::fputs("cutreel-script: --save needs a project path to save to\n", stderr);
        return 2;
    }

#ifdef _WIN32
    // Lines end in "\n" on every platform. Text mode would turn each into
    // "\r\n" on the way out, which is a protocol that depends on who reads it.
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    zaro::platform::ffmpeg::installLogHandler(false);

    zaro::model::Project project;
    zaro::script::ProjectFile file;
    file.path = path;
    if (!path.empty() && !fresh) {
        auto loaded = zaro::io::loadProject(path);
        if (!loaded) {
            std::fprintf(stderr, "cutreel-script: %s\n", loaded.error().toString().c_str());
            return 1;
        }
        project = std::move(loaded->project);
        zaro::platform::ffmpeg::catchUpSavedProbes(project);
        file.unknown = loaded->unknown;
    } else if (fresh && !path.empty() && std::filesystem::exists(path)) {
        // --new over an existing file would replace somebody's project with an
        // empty one the moment the script saved. Asking for that is too easy
        // to do by accident to allow.
        std::fprintf(stderr, "cutreel-script: %s already exists; open it without --new\n",
                     path.c_str());
        return 2;
    }

    // Before the session, so it outlives every render the session runs.
    //
    // Made only when a script first renders: Qt's font engine needs an
    // application object even with no window, and a script that only edits
    // should not pay for one. On Linux with no display it is told there is no
    // screen, as cutreel-render does, or Qt would stop the program looking for
    // one.
    std::optional<QGuiApplication> fonts;
    const auto prepareFonts = [&fonts]() -> zaro::Status {
        if (!fonts && QCoreApplication::instance() == nullptr) {
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
            if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") &&
                !qEnvironmentVariableIsSet("DISPLAY") &&
                !qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
                qputenv("QT_QPA_PLATFORM", "offscreen");
            }
#endif
            fonts.emplace(qtArgc, qtArgv);
        }
        return {};
    };

    Inbox inbox;
    zaro::edit::CommandStack commands;
    zaro::script::Session session{
        project, commands,
        [](const std::string& media) { return zaro::platform::ffmpeg::probe(media); }, file};
    session.setRenderer(zaro::script::ffmpegRenderer(prepareFonts), [&inbox] {
        const std::lock_guard lock{inbox.mutex};
        inbox.woken = true;
        inbox.changed.notify_one();
    });

    std::thread reader{[&inbox] {
        std::string line;
        while (std::getline(std::cin, line)) {
            const std::lock_guard lock{inbox.mutex};
            inbox.lines.push_back(std::move(line));
            inbox.changed.notify_one();
        }
        const std::lock_guard lock{inbox.mutex};
        inbox.ended = true;
        inbox.changed.notify_one();
    }};

    // Every reply and every notification is written here, on this thread, so
    // a render's notifications always come after the reply that started it.
    {
        std::unique_lock lock{inbox.mutex};
        while (true) {
            inbox.changed.wait(
                lock, [&inbox] { return !inbox.lines.empty() || inbox.woken || inbox.ended; });
            if (!inbox.lines.empty()) {
                std::string line = std::move(inbox.lines.front());
                inbox.lines.pop_front();
                lock.unlock();
                // A writer on Windows may send "\r\n"; the "\r" is not part
                // of the request.
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (line.find_first_not_of(" \t") != std::string::npos) {
                    const std::string reply = session.handle(line);
                    if (!reply.empty()) {
                        writeLine(reply);
                    }
                    writeNotifications(session);
                }
                lock.lock();
                continue;
            }
            if (inbox.woken) {
                inbox.woken = false;
                lock.unlock();
                writeNotifications(session);
                lock.lock();
                continue;
            }
            break;  // input has ended, and every line of it has been answered
        }
    }
    reader.join();

    bool failed = false;
    if (session.inTransaction()) {
        // Input ended with work neither kept nor dropped. Dropping it is the
        // answer that leaves the project as somebody last chose it.
        std::fputs("cutreel-script: input ended inside a transaction; it was aborted\n", stderr);
        session.abortTransaction();
        failed = true;
    }

    // A render the script started is waited for: ending input is how a
    // script says it has nothing more to ask, not that it wants its renders
    // thrown away.
    {
        std::unique_lock lock{inbox.mutex};
        while (session.rendering() || inbox.woken) {
            inbox.changed.wait(lock, [&] { return inbox.woken || !session.rendering(); });
            inbox.woken = false;
            lock.unlock();
            writeNotifications(session);
            lock.lock();
        }
    }
    writeNotifications(session);
    failed = failed || session.anyFailed();

    if (saveAtEnd) {
        if (failed) {
            std::fputs("cutreel-script: not saved, because a request or a render failed\n", stderr);
        } else {
            const std::string& target = session.file()->path;
            if (const auto saved = zaro::io::saveProject(project, target, session.file()->unknown);
                !saved) {
                std::fprintf(stderr, "cutreel-script: %s\n", saved.error().toString().c_str());
                return 1;
            }
        }
    }
    return failed ? 1 : 0;
}
