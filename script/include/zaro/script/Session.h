// Scripting: the catalogue of methods a script drives the editor through.
//
// A script never sees the model or the edit operations. It sends JSON-RPC 2.0
// requests naming methods in a catalogue, and the catalogue is the whole of
// what is promised to it -- names, parameters, results and error codes, under
// a version number. Behind it, the operations and the model stay free to
// change, which is what keeping them out of a public contract was for. See
// docs/adr/0015-scripting-is-a-json-protocol.md.
//
// Qt-free and decoder-free, like core: the headless `cutreel-script` tool and,
// later, the app are only ways of carrying requests to a `Session`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "zaro/core/Error.h"
#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/io/ProjectIo.h"
#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/model/Project.h"

namespace zaro::script {

/// The catalogue's version. Within one major version a change only adds: a
/// method, an optional parameter, a field in a result, an error code.
struct ApiVersion {
    int major{0};
    int minor{0};
};
inline constexpr ApiVersion kApiVersion{1, 0};

/// What `media.import` reads a file with.
///
/// Probing touches the file system and the decoder, and this library links
/// neither: the caller hands one in. Empty means the session cannot import,
/// and says so when asked to.
using Prober = std::function<Result<media::MediaInfo>(const std::string& path)>;

/// The file a session's project lives in, for `project.open` and
/// `project.save`.
///
/// Only a session that owns its file gets those two methods. In the app the
/// window owns the file, and a script saving behind its back would be a second
/// writer nobody asked for.
struct ProjectFile {
    /// Empty until the project has been saved somewhere.
    std::string path;
    /// What a load found and this build did not understand, written back on
    /// save so a script never deletes what a newer build added.
    std::shared_ptr<const io::UnknownFields> unknown;
};

/// One script's conversation with one project.
///
/// The project and its undo history belong to the caller, and every edit goes
/// through that history: a scripted edit is undone like any other. Outside a
/// transaction each call is its own undo step.
class Session {
public:
    /// `file` set offers `project.open` and `project.save`.
    Session(model::Project& project, edit::CommandStack& commands, Prober prober,
            std::optional<ProjectFile> file = std::nullopt);
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;

    /// One request in -- a JSON-RPC 2.0 request, notification or batch -- and
    /// its reply out, as one line of JSON with no newline.
    ///
    /// Empty when nothing is owed: a notification is never answered, which is
    /// what the protocol says makes it one.
    [[nodiscard]] std::string handle(std::string_view request);

    /// Whether any request so far was answered with an error.
    [[nodiscard]] bool anyFailed() const noexcept;

    /// How many times this session has changed the project: an edit, an
    /// abort that undid some, an open. A host compares it before and after a
    /// request to know whether there is anything to redraw.
    [[nodiscard]] std::uint64_t edits() const noexcept;

    [[nodiscard]] bool inTransaction() const noexcept;
    /// Close an open transaction and undo everything done inside it. For a
    /// connection that ends without committing: half a script's work is not a
    /// state anybody asked for.
    void abortTransaction();

    /// The file, for a session that owns one; it moves when `project.save` is
    /// given a new path.
    [[nodiscard]] const std::optional<ProjectFile>& file() const noexcept;

    struct State;

private:
    std::unique_ptr<State> state_;
};

/// The whole contract as indented JSON: the version, every method with its
/// parameters, and every error code. Indented so a change to it reads as a
/// diff.
///
/// What the contract test compares against its checked-in copy, and what
/// `cutreel-script --contract` prints to refresh that copy.
[[nodiscard]] std::string contract();

}  // namespace zaro::script
