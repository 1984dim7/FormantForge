#pragma once

// Small JSON reader for the measurement files people edit by hand (specimen descriptions). Beyond JSON it accepts
// // and /* */ comments and trailing commas, so a template can explain itself. Errors carry line and column.

#include <string>
#include <utility>
#include <vector>

namespace ff::analysis {

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    bool isObject() const { return type == Type::Object; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    // Member of an object, or nullptr.
    const JsonValue* find(const std::string& key) const;
    double numberOr(const std::string& key, double fallback) const;
    std::string stringOr(const std::string& key, const std::string& fallback) const;
};

bool parseJson(const std::string& text, JsonValue& out, std::string& error);

// Escapes a string for output inside JSON quotes.
std::string jsonEscape(const std::string& s);

} // namespace ff::analysis
