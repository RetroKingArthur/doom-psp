// SPDX-License-Identifier: GPL-2.0-or-later
//
// JSON reader: see m_json.h.

#include "core/m_json.h"

#include <cstdlib>
#include <cstring>

namespace engine {

namespace {

class JsonParser
{
public:
    JsonParser(const char* text, std::size_t length) : p_(text), end_(text + length) {}

    bool parse(JsonValue& out, std::string& error)
    {
        skipSpace();
        if (!value(out, 0) || (skipSpace(), p_ != end_)) {
            if (error_.empty())
                error_ = "unexpected text";
            error = error_ + " (line " + std::to_string(line_) + ")";
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 64;

    bool fail(const char* message)
    {
        if (error_.empty())
            error_ = message;
        return false;
    }

    void skipSpace()
    {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == '\n')) {
            if (*p_ == '\n')
                ++line_;
            ++p_;
        }
    }

    bool literal(const char* word)
    {
        const std::size_t n = std::strlen(word);
        if (static_cast<std::size_t>(end_ - p_) < n || std::memcmp(p_, word, n) != 0)
            return fail("unknown word");
        p_ += n;
        return true;
    }

    static int hex(char c)
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    }

    void appendUtf8(std::string& out, unsigned code)
    {
        if (code < 0x80) {
            out.push_back(static_cast<char>(code));
        } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }

    bool stringValue(std::string& out)
    {
        ++p_; // the opening quote
        while (p_ < end_ && *p_ != '"') {
            char c = *p_++;
            if (c == '\n')
                ++line_;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (p_ >= end_)
                return fail("unfinished string");
            c = *p_++;
            switch (c) {
            case 'n':
                out.push_back('\n');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'u': {
                if (end_ - p_ < 4)
                    return fail("bad \\u escape");
                unsigned code = 0;
                for (int i = 0; i < 4; ++i) {
                    const int digit = hex(p_[i]);
                    if (digit < 0)
                        return fail("bad \\u escape");
                    code = code * 16 + static_cast<unsigned>(digit);
                }
                p_ += 4;
                appendUtf8(out, code);
                break;
            }
            default: // " \ / and anything else as itself
                out.push_back(c);
                break;
            }
        }
        if (p_ >= end_)
            return fail("unfinished string");
        ++p_; // the closing quote
        return true;
    }

    bool numberValue(double& out)
    {
        const char* start = p_;
        if (p_ < end_ && (*p_ == '-' || *p_ == '+'))
            ++p_;
        while (p_ < end_ && (std::strchr("0123456789.eE+-", *p_) != nullptr))
            ++p_;
        const std::string text(start, p_);
        char* stop = nullptr;
        out = std::strtod(text.c_str(), &stop);
        if (text.empty() || stop != text.c_str() + text.size())
            return fail("bad number");
        return true;
    }

    bool value(JsonValue& out, int depth)
    {
        if (depth > kMaxDepth)
            return fail("nested too deeply");
        if (p_ >= end_)
            return fail("missing value");
        switch (*p_) {
        case '{':
            return objectValue(out, depth);
        case '[':
            return arrayValue(out, depth);
        case '"':
            out.type = JsonValue::Type::String;
            return stringValue(out.string);
        case 't':
            out.type = JsonValue::Type::Bool;
            out.boolean = true;
            return literal("true");
        case 'f':
            out.type = JsonValue::Type::Bool;
            out.boolean = false;
            return literal("false");
        case 'n':
            out.type = JsonValue::Type::Null;
            return literal("null");
        default:
            out.type = JsonValue::Type::Number;
            return numberValue(out.number);
        }
    }

    bool arrayValue(JsonValue& out, int depth)
    {
        out.type = JsonValue::Type::Array;
        ++p_;
        skipSpace();
        if (p_ < end_ && *p_ == ']') {
            ++p_;
            return true;
        }
        for (;;) {
            out.array.emplace_back();
            skipSpace();
            if (!value(out.array.back(), depth + 1))
                return false;
            skipSpace();
            if (p_ < end_ && *p_ == ',') {
                ++p_;
                continue;
            }
            if (p_ < end_ && *p_ == ']') {
                ++p_;
                return true;
            }
            return fail("expected , or ]");
        }
    }

    bool objectValue(JsonValue& out, int depth)
    {
        out.type = JsonValue::Type::Object;
        ++p_;
        skipSpace();
        if (p_ < end_ && *p_ == '}') {
            ++p_;
            return true;
        }
        for (;;) {
            skipSpace();
            if (p_ >= end_ || *p_ != '"')
                return fail("expected a member name");
            std::string key;
            if (!stringValue(key))
                return false;
            skipSpace();
            if (p_ >= end_ || *p_ != ':')
                return fail("expected :");
            ++p_;
            skipSpace();
            out.object.emplace_back(std::move(key), JsonValue{});
            if (!value(out.object.back().second, depth + 1))
                return false;
            skipSpace();
            if (p_ < end_ && *p_ == ',') {
                ++p_;
                continue;
            }
            if (p_ < end_ && *p_ == '}') {
                ++p_;
                return true;
            }
            return fail("expected , or }");
        }
    }

    const char* p_;
    const char* end_;
    int line_ = 1;
    std::string error_;
};

const JsonValue& nullValue()
{
    static const JsonValue none;
    return none;
}

} // namespace

const JsonValue& JsonValue::operator[](const char* key) const
{
    if (type != Type::Object)
        return nullValue();
    for (const auto& member : object)
        if (member.first == key)
            return member.second;
    return nullValue();
}

double JsonValue::numberOr(const char* key, double fallback) const
{
    const JsonValue& v = (*this)[key];
    return v.isNumber() ? v.number : fallback;
}

std::string JsonValue::stringOr(const char* key) const
{
    const JsonValue& v = (*this)[key];
    return v.isString() ? v.string : std::string();
}

bool M_ParseJson(const char* text, std::size_t length, JsonValue& out, std::string& error)
{
    out = JsonValue{};
    return JsonParser(text, length).parse(out, error);
}

} // namespace engine
