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
#include <vector>

#include "zaro/core/Error.h"
#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/io/ProjectIo.h"
#include "zaro/core/media/MediaInfo.h"
#include "zaro/core/model/AudioRole.h"
#include "zaro/core/model/Ids.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/time/RationalTime.h"

namespace zaro::script {

/// The catalogue's version. Within one major version a change only adds: a
/// method, an optional parameter, a field in a result, an error code.
struct ApiVersion {
    int major{0};
    int minor{0};
};
inline constexpr ApiVersion kApiVersion{1, 5};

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

// --- Rendering ----------------------------------------------------------------

/// One render, as the catalogue hands it to the host: frames on the sequence's
/// own rate, and the file to write. The catalogue has checked all of it.
struct RenderSpec {
    model::SequenceId sequence;
    /// Where to write. Not the path the script named: a render is written
    /// beside it under another name and moved over it only once it has
    /// finished, so a failed one never leaves a file that looks complete, nor
    /// takes away the one that was there.
    std::string path;
    std::int64_t startFrame{0};
    std::int64_t frameCount{0};
    bool audio{true};
    /// Copy the source's packets where the render is a piece of one file with
    /// nothing done to it.
    bool allowCopy{true};
    /// Encoder names; empty picks from the container.
    std::string videoCodec;
    std::string audioCodec;
    /// Picture bits per second; zero leaves it to the encoder.
    std::int64_t videoBitRate{0};
    /// The size to write; zero for both keeps the sequence's.
    std::int32_t width{0};
    std::int32_t height{0};
    /// One role's sound and nothing else, a stem; empty is the whole mix.
    std::optional<model::AudioRole> role;
    /// Keep the picture's transparency: clear where nothing covers it.
    bool alpha{false};
    /// Bits a channel for the picture; zero is the file's own.
    std::int32_t bitDepth{0};
};

struct RenderUpdate {
    std::int64_t framesDone{0};
    std::int64_t framesTotal{0};
    double elapsedSeconds{0.0};
};

/// What the encoder says it did, for the script to be told.
struct RenderReport {
    std::int64_t framesEncoded{0};
    /// Text layers drawn as nothing, for want of a font engine.
    std::int64_t textLayersSkipped{0};
    bool copied{false};
    /// Why it was or was not a copy, in words.
    std::string copyReason;
};

/// How a host renders. This library links no encoder: the host hands one in.
struct Renderer {
    /// Run on the session's own thread when a render is asked for, before it
    /// is queued: for what has to be made there and nowhere else, such as a
    /// font engine. An error refuses the render. Empty is always ready.
    std::function<Status()> prepare;
    /// Render a copy of the project. Run on a thread of the session's, never
    /// two at once; `onUpdate` may be called as often as every frame, and
    /// `keepGoing` polled as often, which returning false from should stop it
    /// with a `Cancelled` error.
    std::function<Status(const model::Project& project, const RenderSpec& spec,
                         const std::function<void(const RenderUpdate&)>& onUpdate,
                         const std::function<bool()>& keepGoing, RenderReport& report)>
        render;
};

/// Called from a render's thread when a notification is waiting. Safe to call
/// from any thread, and quick: all it should do is arrange for the host to call
/// `Session::takeNotifications` on the session's own thread.
using Wake = std::function<void()>;

// --- Actions ------------------------------------------------------------------

/// What an action would have shown in a message box, given to the script
/// instead.
struct ActionMessage {
    std::string title;
    std::string text;
    /// A warning rather than information.
    bool warning{false};
};

/// How a host runs an action by id. Only the editor has actions; the catalogue
/// has already checked the id is one a script may run.
using ActionRunner = std::function<Result<std::vector<ActionMessage>>(std::string_view id)>;

/// What an action acts on: where the editor is and what is picked in it.
struct EditorView {
    /// The sequence the editor shows, which its playhead is on.
    model::SequenceId sequence;
    time::RationalTime playhead;
    /// The clips selected, the one the inspector names first.
    std::vector<edit::ClipRef> selection;
};

/// The editor, for the methods only it can answer: its actions, its playhead
/// and its selection. An action works as its keystroke would, at the playhead
/// and on the selection, so a script that is to use one has to be able to put
/// both where it wants them first.
///
/// The catalogue checks everything before it calls these: a playhead on one of
/// the sequence's frames, clips that are in it. The host only does it.
struct Editor {
    ActionRunner run;
    std::function<EditorView()> view;
    std::function<void(const time::RationalTime& at)> setPlayhead;
    /// Select exactly these, the first as the one named first; none clears it.
    std::function<void(const std::vector<edit::ClipRef>& clips)> select;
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

    /// Let the session render, through `render.start`. `wake` is how a
    /// render's thread says a notification is waiting; see `Wake`.
    void setRenderer(Renderer renderer, Wake wake);

    /// Let the session reach the editor: `actions.run` and the `editor.`
    /// methods. Only a session in the editor has one.
    void setEditor(Editor editor);

    /// One request in -- a JSON-RPC 2.0 request, notification or batch -- and
    /// its reply out, as one line of JSON with no newline.
    ///
    /// Empty when nothing is owed: a notification is never answered, which is
    /// what the protocol says makes it one.
    [[nodiscard]] std::string handle(std::string_view request);

    /// What the session has to say that nobody asked for -- a render's
    /// progress and its end -- as lines of JSON-RPC notifications, oldest
    /// first. Taken once: a second call has only what arrived since.
    ///
    /// Call it on the session's thread, after writing the reply to the request
    /// just handled: a render's notifications then always follow the reply
    /// that started it.
    [[nodiscard]] std::vector<std::string> takeNotifications();

    /// Whether a render is queued or under way. Destroying the session stops
    /// any that are, and waits for them.
    [[nodiscard]] bool rendering() const;

    /// Whether any request so far was answered with an error, or any render
    /// failed. A render stopped by `render.cancel` has not failed.
    [[nodiscard]] bool anyFailed() const;

    /// How many times this session has changed the project: an edit, an
    /// abort that undid some, an open. A host compares it before and after a
    /// request to know whether there is anything to redraw. An action's edits
    /// are the host's own, and it redraws for them itself; they are not counted.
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
/// parameters, every notification, the actions a script may run, and every
/// error code. Indented so a change to it reads as a
/// diff.
///
/// What the contract test compares against its checked-in copy, and what
/// `cutreel-script --contract` prints to refresh that copy.
[[nodiscard]] std::string contract();

}  // namespace zaro::script
