#include "microexchange/gateway/json_lite.hpp"

#include <cctype>
#include <limits>

namespace microexchange::gateway {

namespace {

class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {}

    bool parse_root(JsonValue& out, std::string& err) {
        skip_ws();
        if (!parse_value(out, 0, err)) {
            return false;
        }
        skip_ws();
        if (pos_ != s_.size()) {
            err = "Trailing bytes after JSON value";
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 16;

    void skip_ws() noexcept {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool parse_value(JsonValue& out, int depth, std::string& err) {
        if (depth > kMaxDepth) {
            err = "JSON nesting depth exceeded";
            return false;
        }
        skip_ws();
        if (pos_ >= s_.size()) {
            err = "Unexpected end of JSON";
            return false;
        }
        const char c = s_[pos_];
        if (c == '{') {
            return parse_object(out, depth + 1, err);
        }
        if (c == '[') {
            return parse_array(out, depth + 1, err);
        }
        if (c == '"') {
            std::string str;
            if (!parse_string(str, err)) {
                return false;
            }
            out.value = std::move(str);
            return true;
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.value = true;
            return true;
        }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.value = false;
            return true;
        }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.value = nullptr;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            std::int64_t val = 0;
            if (!parse_int64(val, err)) {
                return false;
            }
            out.value = val;
            return true;
        }
        err = "Invalid JSON token";
        return false;
    }

    bool parse_object(JsonValue& out, int depth, std::string& err) {
        ++pos_;  // '{'
        JsonObject obj;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            out.value = std::move(obj);
            return true;
        }
        while (pos_ < s_.size()) {
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != '"') {
                err = "Expected string key in JSON object";
                return false;
            }
            std::string key;
            if (!parse_string(key, err)) {
                return false;
            }
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') {
                err = "Expected ':' in JSON object";
                return false;
            }
            ++pos_;
            JsonValue val;
            if (!parse_value(val, depth, err)) {
                return false;
            }
            obj.insert_or_assign(std::move(key), std::move(val));
            skip_ws();
            if (pos_ >= s_.size()) {
                err = "Unterminated JSON object";
                return false;
            }
            if (s_[pos_] == '}') {
                ++pos_;
                out.value = std::move(obj);
                return true;
            }
            if (s_[pos_] != ',') {
                err = "Expected ',' or '}' in JSON object";
                return false;
            }
            ++pos_;
        }
        err = "Unterminated JSON object";
        return false;
    }

    bool parse_array(JsonValue& out, int depth, std::string& err) {
        ++pos_;  // '['
        JsonArray arr;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            out.value = std::move(arr);
            return true;
        }
        while (pos_ < s_.size()) {
            JsonValue item;
            if (!parse_value(item, depth, err)) {
                return false;
            }
            arr.push_back(std::move(item));
            skip_ws();
            if (pos_ >= s_.size()) {
                err = "Unterminated JSON array";
                return false;
            }
            if (s_[pos_] == ']') {
                ++pos_;
                out.value = std::move(arr);
                return true;
            }
            if (s_[pos_] != ',') {
                err = "Expected ',' or ']' in JSON array";
                return false;
            }
            ++pos_;
        }
        err = "Unterminated JSON array";
        return false;
    }

    bool parse_string(std::string& out, std::string& err) {
        ++pos_;  // '"'
        out.clear();
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                err = "Unescaped control char in JSON string";
                return false;
            }
            if (c == '\\') {
                if (pos_ >= s_.size()) {
                    err = "Incomplete JSON escape";
                    return false;
                }
                const char esc = s_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default:
                        err = "Unsupported JSON escape";
                        return false;
                }
            } else {
                out.push_back(c);
            }
            if (out.size() > 4096) {
                err = "JSON string exceeds max length";
                return false;
            }
        }
        err = "Unterminated JSON string";
        return false;
    }

    bool parse_int64(std::int64_t& out, std::string& err) {
        bool neg = false;
        if (s_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
            err = "Invalid JSON integer";
            return false;
        }
        std::uint64_t acc = 0;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
            const auto d = static_cast<std::uint64_t>(s_[pos_] - '0');
            if (acc > (std::numeric_limits<std::uint64_t>::max() - d) / 10ULL) {
                err = "JSON integer overflow";
                return false;
            }
            acc = acc * 10ULL + d;
            ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E')) {
            err = "Floating-point numbers are disallowed; send integer ticks/paise";
            return false;
        }
        if (neg) {
            constexpr std::uint64_t kMinAbs =
                static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1ULL;
            if (acc > kMinAbs) {
                err = "JSON int64 underflow";
                return false;
            }
            out = (acc == kMinAbs) ? std::numeric_limits<std::int64_t>::min()
                                   : -static_cast<std::int64_t>(acc);
        } else {
            if (acc > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                err = "JSON int64 overflow";
                return false;
            }
            out = static_cast<std::int64_t>(acc);
        }
        return true;
    }

    const std::string& s_;
    std::size_t pos_{0};
};

}  // namespace

bool JsonValue::get_int(const std::string& key, std::int64_t& out) const noexcept {
    const auto* obj = as_object();
    if (obj == nullptr) {
        return false;
    }
    const auto it = obj->find(key);
    if (it == obj->end()) {
        return false;
    }
    const auto* p = std::get_if<std::int64_t>(&it->second.value);
    if (p == nullptr) {
        return false;
    }
    out = *p;
    return true;
}

bool JsonValue::get_u64(const std::string& key, std::uint64_t& out) const noexcept {
    std::int64_t v = 0;
    if (!get_int(key, v) || v < 0) {
        return false;
    }
    out = static_cast<std::uint64_t>(v);
    return true;
}

bool JsonValue::get_string(const std::string& key, std::string& out) const {
    const auto* obj = as_object();
    if (obj == nullptr) {
        return false;
    }
    const auto it = obj->find(key);
    if (it == obj->end()) {
        return false;
    }
    const auto* p = std::get_if<std::string>(&it->second.value);
    if (p == nullptr) {
        return false;
    }
    out = *p;
    return true;
}

bool parse_json(const std::string& input, JsonValue& out, std::string& out_error) {
    Parser p(input);
    return p.parse_root(out, out_error);
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

}  // namespace microexchange::gateway
