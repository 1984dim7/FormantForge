#include "formant/analysis/MiniJson.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ff::analysis {

const JsonValue* JsonValue::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& kv : object) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

double JsonValue::numberOr(const std::string& key, double fallback) const {
    const JsonValue* v = find(key);
    return (v && v->type == Type::Number) ? v->number : fallback;
}

std::string JsonValue::stringOr(const std::string& key, const std::string& fallback) const {
    const JsonValue* v = find(key);
    return (v && v->type == Type::String) ? v->string : fallback;
}

namespace {

struct Parser {
    const std::string& s;
    size_t i = 0;
    std::string error;

    explicit Parser(const std::string& text) : s(text) {}

    bool fail(const std::string& msg) {
        if (!error.empty()) return false;
        int line = 1, col = 1;
        for (size_t k = 0; k < i && k < s.size(); ++k) {
            if (s[k] == '\n') {
                ++line;
                col = 1;
            } else {
                ++col;
            }
        }
        error = "line " + std::to_string(line) + ", column " + std::to_string(col) + ": " + msg;
        return false;
    }

    void skip() {
        for (;;) {
            while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
            if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
                while (i < s.size() && s[i] != '\n') ++i;
            } else if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
                i += 2;
                while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) ++i;
                i = std::min(s.size(), i + 2);
            } else {
                return;
            }
        }
    }

    bool parseString(std::string& out) {
        if (i >= s.size() || s[i] != '"') return fail("expected a string in double quotes");
        ++i;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\') {
                if (i >= s.size()) return fail("text ends inside a string");
                const char e = s[i++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case '/': out += '/'; break;
                    case '\\': out += '\\'; break;
                    case '"': out += '"'; break;
                    case 'u': {
                        if (i + 4 > s.size()) return fail("bad \\u escape");
                        const unsigned long cp = std::strtoul(s.substr(i, 4).c_str(), nullptr, 16);
                        i += 4;
                        if (cp < 0x80) {
                            out += static_cast<char>(cp);
                        } else if (cp < 0x800) {
                            out += static_cast<char>(0xC0 | (cp >> 6));
                            out += static_cast<char>(0x80 | (cp & 0x3F));
                        } else {
                            out += static_cast<char>(0xE0 | (cp >> 12));
                            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (cp & 0x3F));
                        }
                        break;
                    }
                    default: return fail(std::string("unknown escape \\") + e);
                }
            } else {
                out += c;
            }
        }
        if (i >= s.size()) return fail("text ends inside a string");
        ++i;
        return true;
    }

    bool parseValue(JsonValue& v, int depth) {
        if (depth > 64) return fail("nested too deeply");
        skip();
        if (i >= s.size()) return fail("unexpected end of text");
        const char c = s[i];
        if (c == '{') {
            ++i;
            v.type = JsonValue::Type::Object;
            for (;;) {
                skip();
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                std::string key;
                if (!parseString(key)) return false;
                skip();
                if (i >= s.size() || s[i] != ':') return fail("expected ':' after the name \"" + key + "\"");
                ++i;
                JsonValue child;
                if (!parseValue(child, depth + 1)) return false;
                v.object.emplace_back(std::move(key), std::move(child));
                skip();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++i;
            v.type = JsonValue::Type::Array;
            for (;;) {
                skip();
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                JsonValue child;
                if (!parseValue(child, depth + 1)) return false;
                v.array.push_back(std::move(child));
                skip();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            v.type = JsonValue::Type::String;
            return parseString(v.string);
        }
        if (s.compare(i, 4, "true") == 0) {
            v.type = JsonValue::Type::Bool;
            v.boolean = true;
            i += 4;
            return true;
        }
        if (s.compare(i, 5, "false") == 0) {
            v.type = JsonValue::Type::Bool;
            v.boolean = false;
            i += 5;
            return true;
        }
        if (s.compare(i, 4, "null") == 0) {
            v.type = JsonValue::Type::Null;
            i += 4;
            return true;
        }
        if (c == '-' || c == '+' || c == '.' || std::isdigit(static_cast<unsigned char>(c))) {
            char* end = nullptr;
            const double d = std::strtod(s.c_str() + i, &end);
            if (end == s.c_str() + i) return fail("expected a number");
            v.type = JsonValue::Type::Number;
            v.number = d;
            i = static_cast<size_t>(end - s.c_str());
            return true;
        }
        return fail(std::string("unexpected character '") + c + "'");
    }
};

} // namespace

bool parseJson(const std::string& text, JsonValue& out, std::string& error) {
    out = JsonValue{};
    Parser p(text);
    if (!p.parseValue(out, 0)) {
        error = p.error;
        return false;
    }
    p.skip();
    if (p.i != text.size()) {
        p.fail("unexpected text after the end of the value");
        error = p.error;
        return false;
    }
    return true;
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    return out;
}

} // namespace ff::analysis
