// SPDX-License-Identifier: GPL-2.0-or-later
//
// A small JSON reader, for the 2024 re-release's definition lumps (ID24:
// SKYDEFS, the intermission animations): objects, arrays, strings,
// numbers, true, false and null.

#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace engine {

struct JsonValue
{
    enum class Type
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    bool isNull() const { return type == Type::Null; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    bool isArray() const { return type == Type::Array; }
    bool isObject() const { return type == Type::Object; }

    // An object's member, or a null value when there is none (or this is
    // not an object).
    const JsonValue& operator[](const char* key) const;
    // A number member, or `fallback`.
    double numberOr(const char* key, double fallback) const;
    // A string member, or "".
    std::string stringOr(const char* key) const;
};

// Parses `text`; false with `error` set (and a line number) when it is not
// JSON.
bool M_ParseJson(const char* text, std::size_t length, JsonValue& out, std::string& error);

} // namespace engine
