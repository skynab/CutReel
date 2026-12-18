#include "zaro/script/Session.h"

#include <exception>
#include <utility>

#include "Catalogue.h"
#include "Jobs.h"
#include "Wire.h"

namespace zaro::script {

using detail::Failure;
using detail::Json;

struct Session::State {
    detail::Context context;
    bool anyFailed{false};
    /// Last, so it goes first: a render still running is stopped before
    /// anything it was started from is taken away.
    std::unique_ptr<detail::Jobs> jobs;
};

namespace {

/// One line, whatever is in the names: text a script sent that is not valid
/// UTF-8 is replaced rather than allowed to make the reply unwritable.
std::string dump(const Json& value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

Json errorReply(const Json& id, int rpc, const std::string& code, const std::string& message) {
    return Json{{"jsonrpc", "2.0"},
                {"id", id},
                {"error", Json{{"code", rpc}, {"message", message}, {"data", {{"code", code}}}}}};
}

bool isValidId(const Json& id) {
    return id.is_string() || id.is_number_integer() || id.is_null();
}

/// The reply to one request, or nothing for a notification.
std::optional<Json> answer(Session::State& state, const Json& request) {
    if (!request.is_object()) {
        state.anyFailed = true;
        return errorReply(nullptr, detail::kInvalidRequest, "invalid-request",
                          "a request must be a JSON object");
    }
    const bool notification = !request.contains("id");
    const Json id = notification ? Json(nullptr) : request.at("id");
    const auto fail = [&](int rpc, const std::string& code,
                          const std::string& message) -> std::optional<Json> {
        state.anyFailed = true;
        if (notification) {
            return std::nullopt;
        }
        return errorReply(isValidId(id) ? id : Json(nullptr), rpc, code, message);
    };

    if (!isValidId(id) || request.value("jsonrpc", Json()) != "2.0" ||
        !request.contains("method") || !request.at("method").is_string()) {
        return fail(detail::kInvalidRequest, "invalid-request",
                    "a request needs \"jsonrpc\": \"2.0\", a \"method\" and an id that is a "
                    "string, an integer or null");
    }

    const auto& name = request.at("method").get_ref<const std::string&>();
    try {
        const detail::Method* method = detail::findMethod(name);
        if (method == nullptr) {
            throw Failure{detail::kMethodNotFound, "method-not-found",
                          "there is no method called \"" + name + "\""};
        }
        if (method->needsFile && !state.context.file) {
            throw Failure{detail::kRefused, "unsupported",
                          name + " is only offered where the script owns the project file"};
        }
        const detail::Params params{request.value("params", Json()), method->params};
        Json result = method->handler(state.context, params);
        if (notification) {
            return std::nullopt;
        }
        return Json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
    } catch (const Failure& failure) {
        return fail(failure.rpc(), failure.code(), failure.message());
    } catch (const std::exception& e) {
        // Nothing a script did deserves this; it is a bug here, said as one.
        return fail(detail::kInternalError, "internal", e.what());
    }
}

}  // namespace

Session::Session(model::Project& project, edit::CommandStack& commands, Prober prober,
                 std::optional<ProjectFile> file)
    : state_{std::make_unique<State>(State{
          detail::Context{
              project, commands, std::move(prober), std::move(file), std::nullopt, 0, nullptr, {}},
          false, nullptr})} {}

Session::~Session() = default;

std::string Session::handle(std::string_view request) {
    const Json parsed = Json::parse(request, nullptr, false);
    if (parsed.is_discarded()) {
        state_->anyFailed = true;
        return dump(errorReply(nullptr, detail::kParseError, "parse-error", "that is not JSON"));
    }
    if (parsed.is_array()) {
        if (parsed.empty()) {
            state_->anyFailed = true;
            return dump(errorReply(nullptr, detail::kInvalidRequest, "invalid-request",
                                   "a batch needs at least one request"));
        }
        Json replies = Json::array();
        for (const Json& each : parsed) {
            if (auto reply = answer(*state_, each)) {
                replies.push_back(std::move(*reply));
            }
        }
        return replies.empty() ? std::string{} : dump(replies);
    }
    const auto reply = answer(*state_, parsed);
    return reply ? dump(*reply) : std::string{};
}

void Session::setRenderer(Renderer renderer, Wake wake) {
    state_->context.jobs = nullptr;
    state_->jobs = std::make_unique<detail::Jobs>(std::move(renderer), std::move(wake));
    state_->context.jobs = state_->jobs.get();
}

void Session::setActions(ActionRunner run) {
    state_->context.actions = std::move(run);
}

std::vector<std::string> Session::takeNotifications() {
    return state_->jobs != nullptr ? state_->jobs->take() : std::vector<std::string>{};
}

bool Session::rendering() const {
    return state_->jobs != nullptr && state_->jobs->busy();
}

bool Session::anyFailed() const {
    return state_->anyFailed || (state_->jobs != nullptr && state_->jobs->anyFailed());
}

std::uint64_t Session::edits() const noexcept {
    return state_->context.edits;
}

bool Session::inTransaction() const noexcept {
    return state_->context.transactionStart.has_value();
}

void Session::abortTransaction() {
    if (state_->context.transactionStart) {
        detail::endTransaction(state_->context, false);
    }
}

const std::optional<ProjectFile>& Session::file() const noexcept {
    return state_->context.file;
}

std::string contract() {
    Json errors = Json::array();
    for (const detail::ErrorName& each : detail::errorNames()) {
        errors.push_back(Json{{"code", std::string{each.code}}, {"rpc", each.rpc}});
    }
    const Json out{{"version", {{"major", kApiVersion.major}, {"minor", kApiVersion.minor}}},
                   {"methods", detail::describeMethods()},
                   {"notifications", detail::describeNotifications()},
                   {"actions", detail::describeActions()},
                   {"errors", std::move(errors)}};
    return out.dump(2) + "\n";
}

}  // namespace zaro::script
