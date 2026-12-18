#include "Wire.h"

#include <array>
#include <charconv>

namespace zaro::script::detail {
namespace {

constexpr std::array kErrorNames{
    ErrorName{"parse-error", kParseError},
    ErrorName{"invalid-request", kInvalidRequest},
    ErrorName{"method-not-found", kMethodNotFound},
    ErrorName{"invalid-params", kInvalidParams},
    ErrorName{"internal", kInternalError},
    // A request that is well-formed but asks for something the session's state
    // does not allow: committing with no transaction open, opening a project
    // in the middle of one.
    ErrorName{"invalid-state", kRefused},
    // The core's own refusals, by `ErrorCode`.
    ErrorName{"not-found", kRefused},
    ErrorName{"unsupported", kRefused},
    ErrorName{"invalid-data", kRefused},
    ErrorName{"decode-failed", kRefused},
    ErrorName{"io", kRefused},
    ErrorName{"cancelled", kRefused},
    ErrorName{"unknown", kRefused},
    // A render asked to write over a file that is there, without saying it
    // may. Since 1.2.
    ErrorName{"already-exists", kRefused},
};

std::string_view nameOfCode(ErrorCode code) {
    switch (code) {
        case ErrorCode::NotFound:
            return "not-found";
        case ErrorCode::Unsupported:
            return "unsupported";
        case ErrorCode::InvalidData:
            return "invalid-data";
        case ErrorCode::DecodeFailed:
            return "decode-failed";
        case ErrorCode::Io:
            return "io";
        case ErrorCode::Cancelled:
            return "cancelled";
        case ErrorCode::Internal:
            return "internal";
        // Not something an edit says; if one ever does, it is not a failure the
        // script can act on any better than an unknown one.
        case ErrorCode::EndOfStream:
        case ErrorCode::Unknown:
            break;
    }
    return "unknown";
}

std::string_view prefixOf(Kind kind) {
    switch (kind) {
        case Kind::Sequence:
            return "sequence";
        case Kind::Track:
            return "track";
        case Kind::Clip:
            return "clip";
        case Kind::Media:
            return "media";
        case Kind::Marker:
            return "marker";
        case Kind::Transition:
            return "transition";
        case Kind::Link:
            return "link";
        case Kind::Job:
            return "job";
    }
    return "unknown";
}

std::optional<Kind> kindNamed(std::string_view name) {
    for (const Kind kind : {Kind::Sequence, Kind::Track, Kind::Clip, Kind::Media, Kind::Marker,
                            Kind::Transition, Kind::Job}) {
        if (prefixOf(kind) == name) {
            return kind;
        }
    }
    return std::nullopt;
}

/// The value of an id string of `kind`, or nothing if it is not one. Zero is
/// not an id: the model reserves it for "none".
std::optional<std::uint64_t> parseId(Kind kind, const Json& value) {
    if (!value.is_string()) {
        return std::nullopt;
    }
    const auto& text = value.get_ref<const std::string&>();
    const std::string_view prefix = prefixOf(kind);
    if (text.size() <= prefix.size() + 1 || text.compare(0, prefix.size(), prefix) != 0 ||
        text[prefix.size()] != '-') {
        return std::nullopt;
    }
    const char* first = text.data() + prefix.size() + 1;
    const char* last = text.data() + text.size();
    std::uint64_t out = 0;
    const auto [end, error] = std::from_chars(first, last, out);
    if (error != std::errc{} || end != last || out == 0) {
        return std::nullopt;
    }
    return out;
}

std::optional<time::Rational> parseRate(const Json& value) {
    if (!value.is_string()) {
        return std::nullopt;
    }
    const auto parsed = time::Rational::parse(value.get_ref<const std::string&>());
    if (!parsed || !parsed->isPositive()) {
        return std::nullopt;
    }
    return parsed;
}

bool isTime(const Json& value) {
    if (!value.is_object() || value.size() != 2 || !value.contains("frames") ||
        !value.contains("rate")) {
        return false;
    }
    return value.at("frames").is_number_integer() && parseRate(value.at("rate")).has_value();
}

/// Whether `value` is of declared `type`.
bool fits(std::string_view type, const Json& value) {
    if (type == "string") {
        return value.is_string();
    }
    if (type == "integer") {
        return value.is_number_integer();
    }
    if (type == "number") {
        return value.is_number();
    }
    if (type == "numbers") {
        if (!value.is_object()) {
            return false;
        }
        for (const auto& each : value) {
            if (!each.is_number()) {
                return false;
            }
        }
        return true;
    }
    if (type == "boolean") {
        return value.is_boolean();
    }
    if (type == "time") {
        return isTime(value);
    }
    if (type == "rate") {
        return parseRate(value).has_value();
    }
    if (type.starts_with("id:")) {
        const auto kind = kindNamed(type.substr(3));
        return kind && parseId(*kind, value);
    }
    if (type.starts_with("ids:")) {
        const auto kind = kindNamed(type.substr(4));
        if (!kind || !value.is_array() || value.empty()) {
            return false;
        }
        for (const Json& each : value) {
            if (!parseId(*kind, each)) {
                return false;
            }
        }
        return true;
    }
    if (type.starts_with("enum:")) {
        if (!value.is_string()) {
            return false;
        }
        const auto& text = value.get_ref<const std::string&>();
        std::string_view options = type.substr(5);
        while (!options.empty()) {
            const auto bar = options.find('|');
            if (options.substr(0, bar) == text) {
                return true;
            }
            options = bar == std::string_view::npos ? std::string_view{} : options.substr(bar + 1);
        }
        return false;
    }
    return false;
}

std::string describeType(std::string_view type) {
    if (type == "time") {
        return "a time, {\"frames\": <integer>, \"rate\": \"<num>/<den>\"}";
    }
    if (type == "rate") {
        return "a frame rate such as \"25\" or \"30000/1001\"";
    }
    if (type.starts_with("id:")) {
        return "an id such as \"" + std::string{type.substr(3)} + "-1\"";
    }
    if (type.starts_with("ids:")) {
        return "a non-empty list of ids such as [\"" + std::string{type.substr(4)} + "-1\"]";
    }
    if (type.starts_with("enum:")) {
        return "one of " + std::string{type.substr(5)};
    }
    if (type == "numbers") {
        return "an object of named numbers, such as {\"radius\": 4}";
    }
    return "a " + std::string{type};
}

}  // namespace

std::span<const ErrorName> errorNames() {
    return kErrorNames;
}

void invalidParams(std::string message) {
    throw Failure{kInvalidParams, "invalid-params", std::move(message)};
}

void invalidState(std::string message) {
    throw Failure{kRefused, "invalid-state", std::move(message)};
}

void notFound(std::string message) {
    throw Failure{kRefused, "not-found", std::move(message)};
}

void refused(const Error& error) {
    // The core's own bug is the protocol's internal error, and is listed once.
    const int rpc = error.code() == ErrorCode::Internal ? kInternalError : kRefused;
    throw Failure{rpc, std::string{nameOfCode(error.code())}, error.message()};
}

void refusedAs(std::string code, std::string message) {
    throw Failure{kRefused, std::move(code), std::move(message)};
}

std::string_view errorCodeName(ErrorCode code) {
    return nameOfCode(code);
}

std::string encodeId(Kind kind, std::uint64_t value) {
    return std::string{prefixOf(kind)} + "-" + std::to_string(value);
}

Json encodeTime(const time::RationalTime& t) {
    return Json{{"frames", t.frames()}, {"rate", t.rate().toString()}};
}

Json encodeRate(const time::Rational& rate) {
    return rate.toString();
}

time::RationalTime exactlyAt(const time::RationalTime& t, const time::Rational& rate,
                             std::string_view what) {
    const time::RationalTime converted = t.rescaledTo(rate);
    if (!(converted == t)) {
        invalidParams(std::string{what} + " falls between two frames at " + rate.toString() +
                      " frames a second");
    }
    return converted;
}

Params::Params(const Json& given, std::span<const ParamSpec> spec)
    // Parentheses, not braces: a JSON value brace-initialised from one JSON
    // value is an array holding it.
    : given_(given.is_null() ? Json::object() : given) {
    if (!given_.is_object()) {
        // Named parameters only. A position in a list means nothing once a
        // parameter is added in front of it, and adding is all a minor version
        // may do.
        invalidParams("params must be an object of named parameters");
    }
    for (const auto& [name, value] : given_.items()) {
        const ParamSpec* known = nullptr;
        for (const ParamSpec& each : spec) {
            if (each.name == name) {
                known = &each;
            }
        }
        if (known == nullptr) {
            invalidParams("there is no parameter called \"" + name + "\"");
        }
        if (!fits(known->type, value)) {
            invalidParams("\"" + name + "\" should be " + describeType(known->type));
        }
    }
    for (const ParamSpec& each : spec) {
        if (each.required && !given_.contains(std::string{each.name})) {
            invalidParams("\"" + std::string{each.name} + "\" is required");
        }
    }
}

bool Params::has(std::string_view name) const {
    return given_.contains(std::string{name});
}

const Json& Params::at(std::string_view name) const {
    return given_.at(std::string{name});
}

std::string Params::string(std::string_view name) const {
    return at(name).get<std::string>();
}

std::string Params::string(std::string_view name, std::string fallback) const {
    return has(name) ? string(name) : std::move(fallback);
}

std::int64_t Params::integer(std::string_view name) const {
    return at(name).get<std::int64_t>();
}

std::int64_t Params::integer(std::string_view name, std::int64_t fallback) const {
    return has(name) ? integer(name) : fallback;
}

double Params::number(std::string_view name, double fallback) const {
    return has(name) ? at(name).get<double>() : fallback;
}

std::vector<std::pair<std::string, double>> Params::numbers(std::string_view name) const {
    std::vector<std::pair<std::string, double>> out;
    if (has(name)) {
        for (const auto& [key, value] : at(name).items()) {
            out.emplace_back(key, value.get<double>());
        }
    }
    return out;
}

bool Params::boolean(std::string_view name, bool fallback) const {
    return has(name) ? at(name).get<bool>() : fallback;
}

time::RationalTime Params::time(std::string_view name) const {
    const Json& value = at(name);
    return time::RationalTime{value.at("frames").get<std::int64_t>(), *parseRate(value.at("rate"))};
}

time::Rational Params::rate(std::string_view name) const {
    return *parseRate(at(name));
}

std::uint64_t Params::idValue(std::string_view name, Kind kind) const {
    return *parseId(kind, at(name));
}

model::SequenceId Params::sequence(std::string_view name) const {
    return model::SequenceId{idValue(name, Kind::Sequence)};
}

model::TrackId Params::track(std::string_view name) const {
    return model::TrackId{idValue(name, Kind::Track)};
}

model::ClipId Params::clip(std::string_view name) const {
    return model::ClipId{idValue(name, Kind::Clip)};
}

model::MediaRefId Params::media(std::string_view name) const {
    return model::MediaRefId{idValue(name, Kind::Media)};
}

model::MarkerId Params::marker(std::string_view name) const {
    return model::MarkerId{idValue(name, Kind::Marker)};
}

model::TransitionId Params::transition(std::string_view name) const {
    return model::TransitionId{idValue(name, Kind::Transition)};
}

std::vector<model::ClipId> Params::clips(std::string_view name) const {
    std::vector<model::ClipId> out;
    for (const Json& each : at(name)) {
        out.emplace_back(*parseId(Kind::Clip, each));
    }
    return out;
}

std::uint64_t Params::job(std::string_view name) const {
    return idValue(name, Kind::Job);
}

}  // namespace zaro::script::detail
