// The method catalogue: every method a script can call, as data.
//
// Like the action catalogue in ui-core, the list is the source of truth.
// `api.methods` reads it, the contract test compares what that says against a
// checked-in copy, and adding a method is one entry rather than a hunt.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/model/Project.h"
#include "zaro/script/Session.h"

#include "Wire.h"

namespace zaro::script::detail {

class Jobs;

/// What a method runs against.
struct Context {
    model::Project& project;
    edit::CommandStack& commands;
    Prober prober;
    std::optional<ProjectFile> file;
    /// Where the undo history stood when the open transaction began, or
    /// nothing when none is open.
    std::optional<std::size_t> transactionStart;
    /// Bumped whenever the project changes; see `Session::edits`.
    std::uint64_t edits{0};
    /// The session's renders, or null where it cannot render.
    Jobs* jobs{nullptr};
    /// The editor's actions, or empty where there is no editor.
    ActionRunner actions;
};

using Handler = Json (*)(Context& context, const Params& params);

struct Method {
    std::string_view name;
    ApiVersion since;
    /// One sentence on what it does, for `api.methods`.
    std::string_view summary;
    std::span<const ParamSpec> params;
    /// The shape of the result, in words.
    std::string_view returns;
    /// Offered only to a session that owns its project file.
    bool needsFile;
    Handler handler;
};

/// Every method, once, in the order `api.methods` lists them.
[[nodiscard]] std::span<const Method> methods();
[[nodiscard]] const Method* findMethod(std::string_view name);

/// `api.methods`' answer: every method, with its parameters.
[[nodiscard]] Json describeMethods();

/// Every notification a session sends, with its parameters.
[[nodiscard]] Json describeNotifications();

/// The ids of every action a script may run, in the catalogue's order.
[[nodiscard]] Json describeActions();

/// Close the open transaction: keep what it did, or undo all of it.
void endTransaction(Context& context, bool keep);

}  // namespace zaro::script::detail
