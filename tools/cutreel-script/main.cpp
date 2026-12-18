// Drives a project with a script, headless.
//
// Reads JSON-RPC 2.0 requests from stdin, one a line, and writes each reply to
// stdout as one line. What the requests can ask for is the method catalogue in
// zaro/script -- the contract a script is written against -- and nothing here
// adds to it: this is a way of carrying requests, as the app's socket will be.
// Anything for a person to read goes to stderr, so stdout stays the protocol.

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/io/ProjectIo.h"
#include "zaro/platform/ffmpeg/FFmpegMedia.h"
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
        "  --save       when input ends, save the project to its file -- only if\n"
        "               every request succeeded\n"
        "  --contract   print the method catalogue's contract and exit\n"
        "  --version    print the version and exit\n",
        stderr);
}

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
        file.unknown = loaded->unknown;
    } else if (fresh && !path.empty() && std::filesystem::exists(path)) {
        // --new over an existing file would replace somebody's project with an
        // empty one the moment the script saved. Asking for that is too easy
        // to do by accident to allow.
        std::fprintf(stderr, "cutreel-script: %s already exists; open it without --new\n",
                     path.c_str());
        return 2;
    }

    zaro::edit::CommandStack commands;
    zaro::script::Session session{
        project, commands,
        [](const std::string& media) { return zaro::platform::ffmpeg::probe(media); }, file};

    std::string line;
    while (std::getline(std::cin, line)) {
        // A writer on Windows may send "\r\n"; the "\r" is not part of the
        // request.
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.find_first_not_of(" \t") == std::string::npos) {
            continue;
        }
        const std::string reply = session.handle(line);
        if (!reply.empty()) {
            std::fwrite(reply.data(), 1, reply.size(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
        }
    }

    bool failed = session.anyFailed();
    if (session.inTransaction()) {
        // Input ended with work neither kept nor dropped. Dropping it is the
        // answer that leaves the project as somebody last chose it.
        std::fputs("cutreel-script: input ended inside a transaction; it was aborted\n", stderr);
        session.abortTransaction();
        failed = true;
    }

    if (saveAtEnd) {
        if (failed) {
            std::fputs("cutreel-script: not saved, because a request failed\n", stderr);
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
