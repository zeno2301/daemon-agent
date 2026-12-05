#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace daemon_agent::json {

// A minimal, dependency-free JSON value tree with a recursive-descent parser.
//
// It covers the subset needed by the ingest endpoint: objects, arrays,
// strings, numbers, booleans and null. Numbers are stored as `double`.
// Object members keep their original order and are looked up linearly, which
// is adequate for the small snapshot documents produced by the agent.
class Value {
public:
    using Array = std::vector<Value>;
    using Member = std::pair<std::string, Value>;
    using Object = std::vector<Member>;

    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    explicit Value(bool value) : type_(Type::Bool), bool_(value) {}
    explicit Value(double value) : type_(Type::Number), number_(value) {}
    explicit Value(std::string value)
        : type_(Type::String), string_(std::move(value)) {}
    explicit Value(Array value) : type_(Type::Array), array_(std::move(value)) {}
    explicit Value(Object value)
        : type_(Type::Object), object_(std::move(value)) {}

    Type type() const { return type_; }

    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool() const { return bool_; }
    double asNumber() const { return number_; }
    const std::string& asString() const { return string_; }
    const Array& asArray() const { return array_; }
    const Object& asObject() const { return object_; }

    // Returns the member stored under `key`, or nullptr when the value is not
    // an object or the key is absent.
    const Value* find(std::string_view key) const {
        if (type_ != Type::Object) {
            return nullptr;
        }
        for (const Member& member : object_) {
            if (member.first == key) {
                return &member.second;
            }
        }
        return nullptr;
    }

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    Array array_;
    Object object_;
};

// Parses `text` into `out`. On success returns true. On failure returns false
// and stores a human-readable reason in `error`.
bool parse(std::string_view text, Value& out, std::string& error);

}  // namespace daemon_agent::json
