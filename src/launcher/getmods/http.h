// SPDX-License-Identifier: GPL-2.0-or-later
//
// A file or an answer fetched from a web server (HTTP/1.1, GET), a little at
// a time: poll(), from the launcher's loop. No redirects, no cookies,
// nothing sent but what is asked for.
//
#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

class HttpGet
{
public:
    enum class State
    {
        Working,
        Done,
        Failed,
    };
    // What arrives, in order; false stops it (the Memory Stick is full).
    using Sink = std::function<bool(const char* data, std::size_t size)>;

    // A part of a file: `count` bytes from `from` on. `whole`: the file's
    // size (another one: not the file meant, refused).
    struct Range
    {
        std::int64_t from = 0, count = 0, whole = 0;
    };

    // `target` ("/a/b?c=d") from `host`, over `socket`; more than `most`
    // bytes: refused. `range`: that part only (count 0: all of it).
    HttpGet(std::unique_ptr<platform::StreamSocket> socket, const std::string& host,
            const std::string& target, Sink sink, std::int64_t most);
    HttpGet(std::unique_ptr<platform::StreamSocket> socket, const std::string& host,
            const std::string& target, Sink sink, std::int64_t most, const Range& range);

    // Goes on for at most about `micros`.
    State poll(std::uint32_t micros);

    std::int64_t got() const { return got_; }
    std::int64_t length() const { return length_; } // (-1: not said)
    int status() const { return status_; }          // HTTP's (0: none yet)
    const std::string& error() const { return error_; }
    // Failed with a redirect (301, 302, 303, 307, 308): where to (its
    // Location), else empty. (Not followed: another host is another
    // connection, the caller's.)
    const std::string& movedTo() const { return movedTo_; }

private:
    State fail(const std::string& why);
    bool step(); // whether anything moved
    bool head();
    bool take(const char* data, std::size_t size);
    bool takeChunked(const char* data, std::size_t size);

    std::unique_ptr<platform::StreamSocket> socket_;
    Sink sink_;
    std::int64_t most_;
    Range range_;
    State state_ = State::Working;
    std::string error_;
    std::string movedTo_;
    std::string out_;      // the request, from sent_
    std::size_t sent_ = 0; //
    std::string in_;       // the head so far; chunked: a size line so far
    bool headDone_ = false;
    int status_ = 0;
    std::int64_t length_ = -1, got_ = 0;
    bool chunked_ = false;
    std::int64_t chunkLeft_ = 0; // (-1: its end line is due; -2: the last was)
    std::uint64_t moved_ = 0;    // when anything last did
    std::vector<char> buffer_;
};

// Text as a query's value ("a b" -> "a%20b").
std::string UrlEncoded(const std::string& text);

} // namespace engine::launcher
