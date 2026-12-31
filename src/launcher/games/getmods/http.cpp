// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/getmods/http.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <utility>

namespace engine::launcher {

namespace {

constexpr std::uint64_t kSilenceUs = 20 * 1000000ull;
constexpr std::size_t kHeadMost = 16 * 1024;
constexpr std::size_t kBuffer = 16 * 1024;
constexpr std::int64_t kLineDue = -1, kLastWas = -2; // chunkLeft_

std::uint64_t now()
{
    return platform::system().microseconds();
}

std::string headerOf(const std::string& head, const char* name)
{
    const std::size_t length = std::strlen(name);
    for (std::size_t at = head.find("\r\n"); at != std::string::npos; at = head.find("\r\n", at)) {
        at += 2;
        if (strncasecmp(head.c_str() + at, name, length) != 0 || head[at + length] != ':')
            continue;
        std::size_t from = at + length + 1;
        const std::size_t end = std::min(head.find("\r\n", from), head.size());
        while (from < end && head[from] == ' ')
            ++from;
        return head.substr(from, end - from);
    }
    return {};
}

} // namespace

std::string UrlEncoded(const std::string& text)
{
    std::string out;
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) || std::strchr("-_.~", c)) {
            out += c;
        } else {
            char code[4];
            std::snprintf(code, sizeof(code), "%%%02X", static_cast<unsigned char>(c));
            out += code;
        }
    }
    return out;
}

HttpGet::HttpGet(std::unique_ptr<platform::StreamSocket> socket, const std::string& host,
                 const std::string& target, Sink sink, std::int64_t most)
    : HttpGet(std::move(socket), host, target, std::move(sink), most, Range{})
{}

HttpGet::HttpGet(std::unique_ptr<platform::StreamSocket> socket, const std::string& host,
                 const std::string& target, Sink sink, std::int64_t most, const Range& range)
    : socket_(std::move(socket)), sink_(std::move(sink)), most_(most), range_(range), moved_(now()),
      buffer_(kBuffer)
{
    out_ = "GET " + target + " HTTP/1.1\r\nHost: " + host +
           "\r\nUser-Agent: modlist/1\r\nAccept: */*\r\n";
    if (range_.count > 0)
        out_ += "Range: bytes=" + std::to_string(range_.from) + "-" +
                std::to_string(range_.from + range_.count - 1) + "\r\n";
    out_ += "Connection: close\r\n\r\n";
    if (!socket_)
        fail("NO CONNECTION TO " + host);
}

HttpGet::State HttpGet::fail(const std::string& why)
{
    if (state_ == State::Working) {
        state_ = State::Failed;
        error_ = why;
    }
    socket_.reset();
    return state_;
}

HttpGet::State HttpGet::poll(std::uint32_t micros)
{
    const std::uint64_t until = now() + micros;
    while (state_ == State::Working) {
        const std::uint64_t t = now();
        if (step())
            moved_ = t;
        else if (state_ == State::Working && t - moved_ > kSilenceUs)
            return fail("NO ANSWER");
        else if (t < until)
            platform::system().sleepMicroseconds(1000);
        if (now() >= until)
            break;
    }
    return state_;
}

bool HttpGet::step()
{
    if (sent_ < out_.size()) {
        const int n = socket_->send(out_.data() + sent_, out_.size() - sent_);
        if (n < 0)
            fail("THE CONNECTION WAS REFUSED");
        else
            sent_ += static_cast<std::size_t>(n);
        return n > 0;
    }
    const int n = socket_->receive(buffer_.data(), buffer_.size());
    if (n == 0)
        return false;
    if (n < 0) {
        // Its end: right where the length said (or where none was said).
        const bool whole =
            headDone_ && (chunked_ ? chunkLeft_ == kLastWas : length_ < 0 || got_ == length_);
        if (!whole)
            fail(headDone_ ? "CUT SHORT" : "THE CONNECTION WAS CLOSED");
        else
            state_ = State::Done;
        return true;
    }
    const auto size = static_cast<std::size_t>(n);
    if (headDone_) {
        take(buffer_.data(), size);
        return true;
    }
    in_.append(buffer_.data(), size);
    const std::size_t end = in_.find("\r\n\r\n");
    if (end == std::string::npos) {
        if (in_.size() > kHeadMost)
            fail("NOT AN ANSWER");
        return true;
    }
    const std::string body = in_.substr(end + 4);
    in_.resize(end);
    if (!head())
        return true;
    in_.clear();
    headDone_ = true;
    take(body.data(), body.size());
    return true;
}

bool HttpGet::head()
{
    if (in_.compare(0, 7, "HTTP/1.") != 0 || in_.size() < 12) {
        fail("NOT AN ANSWER");
        return false;
    }
    status_ = std::atoi(in_.c_str() + 9);
    if (range_.count > 0 && (status_ == 200 || status_ == 206)) {
        // ("bytes 0-99/1234"; all of the file instead: not wanted.)
        const std::string wanted = "bytes " + std::to_string(range_.from) + "-" +
                                   std::to_string(range_.from + range_.count - 1) + "/" +
                                   std::to_string(range_.whole);
        if (status_ != 206 || headerOf(in_, "Content-Range") != wanted) {
            fail("NOT THE PART ASKED FOR");
            return false;
        }
    } else if (status_ != 200) {
        if (status_ == 301 || status_ == 302 || status_ == 303 || status_ == 307 || status_ == 308)
            movedTo_ = headerOf(in_, "Location");
        fail(status_ == 404 ? "NOT THERE ANY MORE"
                            : "THE SERVER SAID NO (" + std::to_string(status_) + ")");
        return false;
    }
    chunked_ = strcasecmp(headerOf(in_, "Transfer-Encoding").c_str(), "chunked") == 0;
    const std::string length = headerOf(in_, "Content-Length");
    if (!chunked_ && !length.empty())
        length_ = std::strtoll(length.c_str(), nullptr, 10);
    if (length_ > most_) {
        fail("TOO BIG");
        return false;
    }
    return true;
}

bool HttpGet::take(const char* data, std::size_t size)
{
    if (chunked_)
        return takeChunked(data, size);
    if (length_ >= 0)
        size = static_cast<std::size_t>(
            std::min<std::int64_t>(static_cast<std::int64_t>(size), length_ - got_));
    got_ += static_cast<std::int64_t>(size);
    if (got_ > most_) {
        fail("TOO BIG");
        return false;
    }
    if (size > 0 && !sink_(data, size)) {
        fail("THE MEMORY STICK TOOK NO MORE");
        return false;
    }
    if (length_ >= 0 && got_ == length_) {
        state_ = State::Done;
        socket_.reset();
    }
    return true;
}

// The body in pieces, each after its size (hexadecimal) on a line; 0: the end.
bool HttpGet::takeChunked(const char* data, std::size_t size)
{
    std::size_t at = 0;
    while (at < size && state_ == State::Working) {
        if (chunkLeft_ > 0) {
            const auto n = static_cast<std::size_t>(
                std::min<std::int64_t>(static_cast<std::int64_t>(size - at), chunkLeft_));
            got_ += static_cast<std::int64_t>(n);
            if (got_ > most_) {
                fail("TOO BIG");
                return false;
            }
            if (!sink_(data + at, n)) {
                fail("THE MEMORY STICK TOOK NO MORE");
                return false;
            }
            at += n;
            chunkLeft_ -= static_cast<std::int64_t>(n);
            if (chunkLeft_ == 0)
                chunkLeft_ = kLineDue;
            continue;
        }
        // A line: the piece's end (empty), or the next one's size.
        const char c = data[at++];
        if (c != '\n') {
            if (in_.size() > 64) {
                fail("NOT AN ANSWER");
                return false;
            }
            if (c != '\r')
                in_ += c;
            continue;
        }
        if (chunkLeft_ == kLineDue) {
            chunkLeft_ = 0;
            if (in_.empty())
                continue;
        }
        char* end = nullptr;
        const long long next = std::strtoll(in_.c_str(), &end, 16);
        if (end == in_.c_str() || next < 0) {
            fail("NOT AN ANSWER");
            return false;
        }
        in_.clear();
        if (next == 0) {
            chunkLeft_ = kLastWas;
            state_ = State::Done;
            socket_.reset();
        } else {
            chunkLeft_ = next;
        }
    }
    return true;
}

} // namespace engine::launcher
