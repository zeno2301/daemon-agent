#include "json/json.hpp"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace daemon_agent::json {
namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Encodes a Unicode code point as UTF-8 (up to U+10FFFF).
void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out += static_cast<char>(cp);
    } else if (cp <= 0x7FF) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

bool hexValue(char c, std::uint32_t& out) {
    if (c >= '0' && c <= '9') {
        out = static_cast<std::uint32_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        out = static_cast<std::uint32_t>(c - 'a' + 10);
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        out = static_cast<std::uint32_t>(c - 'A' + 10);
        return true;
    }
    return false;
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool parse(Value& out, std::string& error) {
        skipWhitespace();
        if (!parseValue(out, error)) {
            return false;
        }
        skipWhitespace();
        if (pos_ != text_.size()) {
            error = "trailing characters after JSON value";
            return false;
        }
        return true;
    }

private:
    // Upper bound on container nesting, to keep hostile input from exhausting
    // the stack.
    static constexpr int kMaxDepth = 64;

    // RAII guard that tracks the current recursion depth.
    struct DepthGuard {
        int& depth;
        bool ok;
        explicit DepthGuard(int& d) : depth(d), ok(++d <= kMaxDepth) {}
        ~DepthGuard() { --depth; }
    };

    void skipWhitespace() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '	' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool matchLiteral(std::string_view literal) {
        if (text_.size() - pos_ < literal.size()) {
            return false;
        }
        if (text_.compare(pos_, literal.size(), literal) != 0) {
            return false;
        }
        pos_ += literal.size();
        return true;
    }

    bool parseValue(Value& out, std::string& error) {
        skipWhitespace();
        if (pos_ >= text_.size()) {
            error = "unexpected end of input";
            return false;
        }
        switch (text_[pos_]) {
            case '{':
                return parseObject(out, error);
            case '[':
                return parseArray(out, error);
            case '"': {
                std::string str;
                if (!parseString(str, error)) {
                    return false;
                }
                out = Value(std::move(str));
                return true;
            }
            case 't':
                if (matchLiteral("true")) {
                    out = Value(true);
                    return true;
                }
                error = "invalid literal";
                return false;
            case 'f':
                if (matchLiteral("false")) {
                    out = Value(false);
                    return true;
                }
                error = "invalid literal";
                return false;
            case 'n':
                if (matchLiteral("null")) {
                    out = Value();
                    return true;
                }
                error = "invalid literal";
                return false;
            default:
                return parseNumber(out, error);
        }
    }

    bool parseNumber(Value& out, std::string& error) {
        const std::size_t start = pos_;
        if (pos_ < text_.size() && text_[pos_] == '-') {
            ++pos_;
        }

        bool hasDigits = false;
        while (pos_ < text_.size() && isDigit(text_[pos_])) {
            ++pos_;
            hasDigits = true;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            while (pos_ < text_.size() && isDigit(text_[pos_])) {
                ++pos_;
                hasDigits = true;
            }
        }
        if (hasDigits && pos_ < text_.size() &&
            (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() &&
                (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < text_.size() && isDigit(text_[pos_])) {
                ++pos_;
            }
        }
        if (!hasDigits) {
            error = "invalid number";
            return false;
        }

        const std::string token(text_.substr(start, pos_ - start));
        const double number = std::strtod(token.c_str(), nullptr);
        // Reject values that overflow to +/-infinity: they are not valid JSON
        // numbers and would be stored as non-finite doubles.
        if (!std::isfinite(number)) {
            error = "number out of range";
            return false;
        }
        out = Value(number);
        return true;
    }

    // Reads exactly four hex digits at the current position into `out`.
    bool parseHex4(std::uint32_t& out) {
        out = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos_ >= text_.size()) {
                return false;
            }
            std::uint32_t digit = 0;
            if (!hexValue(text_[pos_], digit)) {
                return false;
            }
            out = (out << 4) | digit;
            ++pos_;
        }
        return true;
    }

    bool parseString(std::string& out, std::string& error) {
        ++pos_;  // skip the opening quote
        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                // RFC 8259 forbids unescaped control characters in strings.
                if (static_cast<unsigned char>(c) < 0x20) {
                    error = "unescaped control character in string";
                    return false;
                }
                out += c;
                continue;
            }
            if (pos_ >= text_.size()) {
                error = "unterminated escape sequence";
                return false;
            }
            const char esc = text_[pos_++];
            switch (esc) {
                case '"':
                    out += '"';
                    break;
                case '\\':
                    out += '\\';
                    break;
                case '/':
                    out += '/';
                    break;
                case 'b':
                    out += '\b';
                    break;
                case 'f':
                    out += '\f';
                    break;
                case 'n':
                    out += '\n';
                    break;
                case 'r':
                    out += '\r';
                    break;
                case 't':
                    out += '	';
                    break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!parseHex4(cp)) {
                        error = "invalid \\u escape";
                        return false;
                    }
                    // Combine a surrogate pair into a single code point.
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos_ + 1 >= text_.size() ||
                            text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
                            error = "unpaired surrogate in \\u escape";
                            return false;
                        }
                        pos_ += 2;
                        std::uint32_t low = 0;
                        if (!parseHex4(low) || low < 0xDC00 || low > 0xDFFF) {
                            error = "invalid \\u escape";
                            return false;
                        }
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        error = "unpaired surrogate in \\u escape";
                        return false;
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default:
                    error = "invalid escape sequence";
                    return false;
            }
        }
        error = "unterminated string";
        return false;
    }

    bool parseObject(Value& out, std::string& error) {
        DepthGuard guard(depth_);
        if (!guard.ok) {
            error = "maximum nesting depth exceeded";
            return false;
        }
        ++pos_;  // skip '{'
        Value::Object object;
        skipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            out = Value(std::move(object));
            return true;
        }
        while (true) {
            skipWhitespace();
            if (pos_ >= text_.size() || text_[pos_] != '"') {
                error = "expected object key";
                return false;
            }
            std::string key;
            if (!parseString(key, error)) {
                return false;
            }
            skipWhitespace();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                error = "expected ':' after object key";
                return false;
            }
            ++pos_;
            Value value;
            if (!parseValue(value, error)) {
                return false;
            }
            object.emplace_back(std::move(key), std::move(value));

            skipWhitespace();
            if (pos_ >= text_.size()) {
                error = "unterminated object";
                return false;
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                break;
            }
            error = "expected ',' or '}' in object";
            return false;
        }
        out = Value(std::move(object));
        return true;
    }

    bool parseArray(Value& out, std::string& error) {
        DepthGuard guard(depth_);
        if (!guard.ok) {
            error = "maximum nesting depth exceeded";
            return false;
        }
        ++pos_;  // skip '['
        Value::Array array;
        skipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            out = Value(std::move(array));
            return true;
        }
        while (true) {
            Value value;
            if (!parseValue(value, error)) {
                return false;
            }
            array.push_back(std::move(value));

            skipWhitespace();
            if (pos_ >= text_.size()) {
                error = "unterminated array";
                return false;
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                break;
            }
            error = "expected ',' or ']' in array";
            return false;
        }
        out = Value(std::move(array));
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    int depth_ = 0;
};

}  // namespace

bool parse(std::string_view text, Value& out, std::string& error) {
    Parser parser(text);
    return parser.parse(out, error);
}

}  // namespace daemon_agent::json
