#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace microexchange::gateway {

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::unordered_map<std::string, JsonValue>;

struct JsonValue {
    using Variant = std::variant<std::nullptr_t, bool, std::int64_t, std::string, JsonArray, JsonObject>;
    Variant value{nullptr};

    [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<JsonObject>(value); }
    [[nodiscard]] bool is_string() const noexcept { return std::holds_alternative<std::string>(value); }
    [[nodiscard]] bool is_int() const noexcept { return std::holds_alternative<std::int64_t>(value); }

    [[nodiscard]] const JsonObject* as_object() const noexcept {
        return std::get_if<JsonObject>(&value);
    }

    [[nodiscard]] bool get_int(const std::string& key, std::int64_t& out) const noexcept;
    [[nodiscard]] bool get_u64(const std::string& key, std::uint64_t& out) const noexcept;
    [[nodiscard]] bool get_string(const std::string& key, std::string& out) const;
};

/// Strict, fail-closed JSON object parser supporting integers (no floats), strings, booleans,
/// null, arrays, and nested objects with depth bounds.
bool parse_json(const std::string& input, JsonValue& out, std::string& out_error);

/// Escape a string safely for JSON output.
std::string json_escape(const std::string& s);

}  // namespace microexchange::gateway
