// How values cross the wire, and how a request's parameters are checked
// against what a method declares.
//
// Private to the library. A failure inside it is thrown as `Failure` and
// caught by `Session::handle`, which turns it into an error reply; nothing is
// thrown past the library's own boundary.
#pragma once

#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "zaro/core/Error.h"
#include "zaro/core/model/Ids.h"
#include "zaro/core/time/Rational.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/script/Session.h"

namespace zaro::script::detail {

/// Ordered, so replies and the contract keep their keys in the order they are
/// written -- a method's name first, not wherever the alphabet puts it.
using Json = nlohmann::ordered_json;

// --- Errors -----------------------------------------------------------------

/// The JSON-RPC codes this library answers with. The protocol fixes the
/// negative ones below -32099; -32000 is the server's own, and carries the
/// contract's name for what went wrong in `data.code`.
inline constexpr int kParseError = -32700;
inline constexpr int kInvalidRequest = -32600;
inline constexpr int kMethodNotFound = -32601;
inline constexpr int kInvalidParams = -32602;
inline constexpr int kInternalError = -32603;
inline constexpr int kRefused = -32000;

/// One entry of the contract's error list.
struct ErrorName {
    std::string_view code;
    int rpc;
};

/// Every error a script can be answered with, once. The contract lists these,
/// so a new one is a minor version and a renamed one a major.
[[nodiscard]] std::span<const ErrorName> errorNames();

/// A request answered with an error.
class Failure : public std::exception {
public:
    Failure(int rpc, std::string code, std::string message)
        : rpc_{rpc}, code_{std::move(code)}, message_{std::move(message)} {}

    [[nodiscard]] int rpc() const noexcept { return rpc_; }
    [[nodiscard]] const std::string& code() const noexcept { return code_; }
    [[nodiscard]] const std::string& message() const noexcept { return message_; }
    [[nodiscard]] const char* what() const noexcept override { return message_.c_str(); }

private:
    int rpc_;
    std::string code_;
    std::string message_;
};

[[noreturn]] void invalidParams(std::string message);
[[noreturn]] void invalidState(std::string message);
[[noreturn]] void notFound(std::string message);
/// An operation refused the edit; its error says why, in the core's terms.
[[noreturn]] void refused(const Error& error);
/// A request answered with an error of the contract's `code`.
[[noreturn]] void refusedAs(std::string code, std::string message);

/// The contract's name for one of the core's error codes.
[[nodiscard]] std::string_view errorCodeName(ErrorCode code);

// --- Ids --------------------------------------------------------------------

/// What an id names. On the wire an id is a string such as `"clip-42"`: the
/// prefix says which kind, and the rest is not the script's business.
/// A job is a render the session is running: not part of the project, and
/// gone with the session.
enum class Kind { Sequence, Track, Clip, Media, Marker, Transition, Link, Job };

[[nodiscard]] std::string encodeId(Kind kind, std::uint64_t value);

template <typename Tag>
[[nodiscard]] Json encode(Kind kind, model::Id<Tag> id) {
    return id.isValid() ? Json(encodeId(kind, id.value())) : Json(nullptr);
}

// --- Time -------------------------------------------------------------------

/// `{"frames": 1001, "rate": "30000/1001"}`. Never seconds as a float.
[[nodiscard]] Json encodeTime(const time::RationalTime& t);
[[nodiscard]] Json encodeRate(const time::Rational& rate);

/// `t` at `rate`, exactly. A time that falls between two frames of `rate` is
/// refused rather than rounded: where a cut lands is the whole point of an
/// edit, and moving it silently by a fraction of a frame is the bug rational
/// time exists to prevent.
[[nodiscard]] time::RationalTime exactlyAt(const time::RationalTime& t, const time::Rational& rate,
                                           std::string_view what);

// --- Parameters -------------------------------------------------------------

/// One parameter a method takes.
///
/// `type` is one of: `string`, `integer`, `number`, `boolean`, `time`,
/// `rate`, `id:<kind>`, `ids:<kind>` (a non-empty array of them), `numbers`
/// (an object whose values are all numbers, keyed by name) and
/// `enum:<a>|<b>|...`. A kind is one an id names, `job` included. The
/// contract publishes these strings as they are. Notifications, which nobody
/// checks a request against, also use `error`: an object of `code` and
/// `message`, from the same list as a reply's.
struct ParamSpec {
    std::string_view name;
    std::string_view type;
    bool required;
    /// The version this parameter arrived in, when that is later than its
    /// method's. Zero, the default, is "with the method": a script can rely on
    /// it wherever the method is there at all.
    ApiVersion since{};
};

/// A request's parameters, checked against what its method declares: nothing
/// unknown, nothing required missing, every value of its declared type. Read
/// back through the accessors, which can then assume all three.
class Params {
public:
    /// Throws `Failure` (invalid params) when `given` does not fit `spec`.
    Params(const Json& given, std::span<const ParamSpec> spec);

    [[nodiscard]] bool has(std::string_view name) const;

    [[nodiscard]] std::string string(std::string_view name) const;
    [[nodiscard]] std::string string(std::string_view name, std::string fallback) const;
    [[nodiscard]] std::int64_t integer(std::string_view name) const;
    [[nodiscard]] std::int64_t integer(std::string_view name, std::int64_t fallback) const;
    [[nodiscard]] double number(std::string_view name, double fallback) const;
    /// A `numbers` parameter, name by name, in the order the script wrote it.
    [[nodiscard]] std::vector<std::pair<std::string, double>> numbers(std::string_view name) const;
    [[nodiscard]] bool boolean(std::string_view name, bool fallback) const;
    [[nodiscard]] time::RationalTime time(std::string_view name) const;
    [[nodiscard]] time::Rational rate(std::string_view name) const;

    [[nodiscard]] model::SequenceId sequence(std::string_view name) const;
    [[nodiscard]] model::TrackId track(std::string_view name) const;
    [[nodiscard]] model::ClipId clip(std::string_view name) const;
    [[nodiscard]] model::MediaRefId media(std::string_view name) const;
    [[nodiscard]] model::MarkerId marker(std::string_view name) const;
    [[nodiscard]] model::TransitionId transition(std::string_view name) const;
    [[nodiscard]] std::vector<model::ClipId> clips(std::string_view name) const;
    [[nodiscard]] std::uint64_t job(std::string_view name) const;

private:
    [[nodiscard]] const Json& at(std::string_view name) const;
    [[nodiscard]] std::uint64_t idValue(std::string_view name, Kind kind) const;

    Json given_;
};

}  // namespace zaro::script::detail
