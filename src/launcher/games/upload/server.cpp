// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/upload/server.h"

#include "launcher/games/upload/page.h"
#include "sys/i_system.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <utility>

namespace engine::launcher {

namespace {

constexpr std::size_t kHeadMost = 4096; // a request's line and headers
constexpr std::size_t kBuffer = 32 * 1024;
constexpr std::size_t kConnections = 6; // (browsers open a few, some unused)
constexpr std::uint64_t kSilenceUs = 15 * 1000000ull;
// After an answer that did not wait for the whole request: what still comes
// is thrown away for so long (closed at once, the browser may lose it).
constexpr std::uint64_t kLingerUs = 2 * 1000000ull;
constexpr int kDeepest = 4; // folders (as the catalogue looks: d_catalog)
constexpr std::size_t kPathMost = 160, kNameMost = 80;
constexpr char kPartSuffix[] = ".wifi-part";
// Kept free: the game's own files (saves, settings, caches).
constexpr std::int64_t kSpareBytes = 4 * 1024 * 1024;

std::uint64_t now()
{
    return platform::system().microseconds();
}

std::string lower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool endsWith(const std::string& s, const std::string& suffix)
{
    return s.size() >= suffix.size() &&
           strcasecmp(s.c_str() + (s.size() - suffix.size()), suffix.c_str()) == 0;
}

std::string root()
{
    return platform::fileSystem().dataDirectory();
}

int hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// `name`'s value in a query ("path=SCYTHE%2FSCYTHE.WAD&..."), decoded; ""
// if there is none, or it is malformed.
std::string queryValue(const std::string& query, const std::string& name)
{
    std::size_t at = 0;
    while (at < query.size()) {
        const std::size_t end = std::min(query.find('&', at), query.size());
        if (query.compare(at, name.size() + 1, name + "=") == 0) {
            std::string value;
            for (std::size_t i = at + name.size() + 1; i < end; ++i) {
                if (query[i] != '%') {
                    value += query[i] == '+' ? ' ' : query[i];
                    continue;
                }
                if (i + 2 >= end)
                    return {};
                const int h = hexDigit(query[i + 1]), l = hexDigit(query[i + 2]);
                if (h < 0 || l < 0)
                    return {};
                value += static_cast<char>(h * 16 + l);
                i += 2;
            }
            return value;
        }
        at = end + 1;
    }
    return {};
}

// A header's value ("" if it is not there).
std::string headerValue(const std::string& head, const char* name)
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

std::string quoted(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            out += ' ';
        } else {
            out += c;
        }
    }
    return out + "\"";
}

} // namespace

bool UploadPathOk(const std::string& path)
{
    if (path.empty() || path.size() > kPathMost)
        return false;
    int depth = 0;
    std::size_t at = 0;
    for (;;) {
        const std::size_t end = std::min(path.find('/', at), path.size());
        const std::string name = path.substr(at, end - at);
        // (No empty name, so no "//" nor a slash at either end; no "." or
        // ".." nor a hidden one; none a FAT disk changes or refuses.)
        if (name.empty() || name.size() > kNameMost || name[0] == '.' || name[0] == ' ' ||
            name.back() == '.' || name.back() == ' ')
            return false;
        for (const char c : name)
            if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e ||
                std::strchr("<>:\"\\|?*", c))
                return false;
        if (end == path.size())
            return depth <= kDeepest;
        ++depth;
        at = end + 1;
    }
}

bool UploadFileOk(const std::string& path)
{
    // (SoundFonts and OPL instrument banks too: the music's, in SOUNDFONTS/.)
    for (const char* kind : {".wad", ".deh", ".bex", ".txt", ".sf2", ".op2"})
        if (endsWith(path, kind))
            return true;
    return false;
}

struct UploadServer::Connection
{
    enum class State
    {
        Head,   // the request coming in
        Body,   // its file
        Answer, // the answer going out
        Linger, // sent; what still comes is thrown away
        Done,
    };
    std::unique_ptr<platform::StreamSocket> socket;
    State state = State::Head;
    std::string in;  // the request so far
    std::string out; // what is still to go out, from `sent`
    std::size_t sent = 0;
    const char* page = nullptr; // after `out`: the page, kept where it is
    std::size_t pageSize = 0;
    std::uint64_t heard = 0; // when anything last moved
    bool unread = false;     // part of the request was not taken
    // A file arriving, or (answering) going out.
    std::unique_ptr<platform::File> file;
    std::string path; // where it goes
    std::int64_t length = 0, got = 0;
};

UploadServer::UploadServer(std::unique_ptr<platform::StreamListener> listener, std::string host,
                           std::vector<Known> known, std::function<std::string()> art)
    : listener_(std::move(listener)), host_(std::move(host)), known_(std::move(known)),
      makeArt_(std::move(art)), buffer_(kBuffer)
{
    sweepParts(root(), 0);
}

UploadServer::~UploadServer()
{
    if (receiving_)
        dropPut(*receiving_);
}

// What an upload cut off left (the console switched off in the middle).
void UploadServer::sweepParts(const std::string& folder, int depth)
{
    for (const std::string& name : platform::fileSystem().list(folder)) {
        if (name.back() == '/') {
            if (depth < kDeepest)
                sweepParts(folder + name, depth + 1);
        } else if (endsWith(name, kPartSuffix)) {
            platform::fileSystem().remove(folder + name);
        }
    }
}

int UploadServer::percent() const
{
    if (!receiving_ || receiving_->length <= 0)
        return 0;
    return static_cast<int>(receiving_->got * 100 / receiving_->length);
}

void UploadServer::poll(std::uint32_t micros)
{
    const std::uint64_t until = now() + micros;
    do {
        while (connections_.size() < kConnections) {
            auto socket = listener_->accept();
            if (!socket)
                break;
            auto c = std::make_unique<Connection>();
            c->socket = std::move(socket);
            c->heard = now();
            connections_.push_back(std::move(c));
        }
        bool moved = false;
        for (auto& c : connections_) {
            const std::uint64_t t = now();
            if (step(*c)) {
                moved = true;
                c->heard = t;
            } else if (t - c->heard >
                       (c->state == Connection::State::Linger ? kLingerUs : kSilenceUs)) {
                c->state = Connection::State::Done;
            }
            if (c->state == Connection::State::Done && receiving_ == c.get())
                dropPut(*c); // (cut off)
        }
        connections_.erase(std::remove_if(connections_.begin(), connections_.end(),
                                          [](const std::unique_ptr<Connection>& c) {
                                              return c->state == Connection::State::Done;
                                          }),
                           connections_.end());
        if (!moved) {
            // (A file arriving: the next of it is a moment away.)
            if (!busy())
                return;
            platform::system().sleepMicroseconds(1000);
        }
    } while (now() < until);
}

bool UploadServer::step(Connection& c)
{
    using State = Connection::State;
    if (c.state == State::Answer) {
        const std::size_t left = c.out.size() - c.sent;
        const int n = left ? c.socket->send(c.out.data() + c.sent, left)
                           : c.socket->send(c.page, std::min<std::size_t>(c.pageSize, 8192));
        if (n < 0) {
            c.state = State::Done;
            return true;
        }
        if (left) {
            c.sent += static_cast<std::size_t>(n);
        } else {
            c.page += n;
            c.pageSize -= static_cast<std::size_t>(n);
        }
        if (c.sent == c.out.size() && c.pageSize == 0) {
            if (c.file && c.got < c.length) {
                // (The file's next piece.)
                c.out.resize(
                    static_cast<std::size_t>(std::min<std::int64_t>(c.length - c.got, 16 * 1024)));
                c.sent = 0;
                const std::size_t read = c.file->read(&c.out[0], c.out.size());
                c.got += static_cast<std::int64_t>(read);
                if (read != c.out.size())
                    c.state = State::Done; // (cut short: the browser sees it)
            } else {
                c.file.reset();
                c.state = c.unread ? State::Linger : State::Done;
            }
        }
        return n > 0;
    }
    char block[8192];
    const int n = c.socket->receive(block, sizeof(block));
    if (n < 0) {
        c.state = State::Done;
        return true;
    }
    if (n == 0)
        return false;
    const auto size = static_cast<std::size_t>(n);
    if (c.state == State::Body) {
        if (!takeBody(c, block, size)) {
            dropPut(c);
            c.unread = true;
            answer(c, 507, "text/plain", "THE MEMORY STICK TOOK NO MORE");
        }
    } else if (c.state == State::Head) {
        c.in.append(block, size);
        if (c.in.find("\r\n\r\n") != std::string::npos) {
            request(c);
        } else if (c.in.size() > kHeadMost) {
            c.unread = true;
            answer(c, 400, "text/plain", "TOO LONG");
        }
    }
    return true;
}

void UploadServer::answer(Connection& c, int code, const char* type, const std::string& body)
{
    const char* what = code == 200   ? "OK"
                       : code == 400 ? "Bad Request"
                       : code == 403 ? "Forbidden"
                       : code == 404 ? "Not Found"
                       : code == 409 ? "Conflict"
                       : code == 507 ? "Insufficient Storage"
                                     : "Error";
    char head[256];
    std::snprintf(head, sizeof(head),
                  "HTTP/1.1 %d %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %u\r\n"
                  "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                  "Connection: close\r\n\r\n",
                  code, what, type, static_cast<unsigned>(body.size() + c.pageSize));
    c.out = head + body;
    c.sent = 0;
    c.state = Connection::State::Answer;
}

void UploadServer::request(Connection& c)
{
    const std::size_t headEnd = c.in.find("\r\n\r\n");
    const std::string head = c.in.substr(0, headEnd);
    const std::string body = c.in.substr(headEnd + 4);
    c.in.clear();
    const std::size_t lineEnd = std::min(head.find("\r\n"), head.size());
    const std::string line = head.substr(0, lineEnd);
    const std::size_t space = line.find(' ');
    const std::size_t second = space == std::string::npos ? space : line.find(' ', space + 1);
    if (second == std::string::npos) {
        answer(c, 400, "text/plain", "NOT A REQUEST");
        return;
    }
    const std::string method = line.substr(0, space);
    std::string target = line.substr(space + 1, second - space - 1);
    std::string query;
    if (const std::size_t mark = target.find('?'); mark != std::string::npos) {
        query = target.substr(mark + 1);
        target.resize(mark);
    }
    const std::string lengthText = headerValue(head, "Content-Length");
    const std::int64_t length =
        lengthText.empty() ? -1 : std::strtoll(lengthText.c_str(), nullptr, 10);
    c.unread = static_cast<std::int64_t>(body.size()) < length;

    // (Another site's name made to lead here, in the player's browser.)
    if (strcasecmp(headerValue(head, "Host").c_str(), host_.c_str()) != 0) {
        answer(c, 403, "text/plain", "NOT THIS CONSOLE'S ADDRESS");
        return;
    }
    if (method == "GET") {
        if (target == "/") {
            visited_ = true;
            c.page = kUploadPage;
            c.pageSize = sizeof(kUploadPage) - 1;
            answer(c, 200, "text/html", "");
        } else if (target == "/api/list") {
            answer(c, 200, "application/json", listing());
        } else if (target == "/api/art") {
            if (art_.empty())
                art_ = makeArt_ ? makeArt_() : "{}";
            answer(c, 200, "application/json", art_);
        } else if (target == "/api/get") {
            beginGet(c, queryValue(query, "path"));
        } else {
            answer(c, 404, "text/plain", "NOT HERE");
        }
        return;
    }
    // (Another site's page can send a form here, but not with this header.)
    if (method != "POST" || headerValue(head, "X-Doom") != "1") {
        answer(c, 403, "text/plain", "ONLY FROM THIS CONSOLE'S PAGE");
        return;
    }
    const std::string path = queryValue(query, "path");
    if (target == "/api/delete") {
        remove(c, path);
        return;
    }
    if (target == "/api/mkdir") {
        makeFolder(c, path);
        return;
    }
    if (target == "/api/move") {
        move(c, path, queryValue(query, "to"));
        return;
    }
    if (target != "/api/put") {
        answer(c, 404, "text/plain", "NOT HERE");
        return;
    }
    beginPut(c, path, length);
    if (c.state != Connection::State::Body)
        return;
    if (!headerValue(head, "Expect").empty())
        c.socket->send("HTTP/1.1 100 Continue\r\n\r\n", 25);
    if (!takeBody(c, body.data(), body.size())) {
        dropPut(c);
        answer(c, 507, "text/plain", "THE MEMORY STICK TOOK NO MORE");
    }
}

// Whether a path is a game's own WAD, has one under it, or is one's folder.
bool UploadServer::kept(const std::string& path) const
{
    const std::string wanted = lower(path);
    return std::any_of(known_.begin(), known_.end(), [&wanted](const Known& k) {
        const std::string own = lower(k.path);
        return k.keep && (own == wanted || own.compare(0, wanted.size() + 1, wanted + "/") == 0);
    });
}

std::string UploadServer::listing() const
{
    std::string items;
    listFolder("", 0, items);
    return "{\"free\":" +
           std::to_string(std::max<std::int64_t>(platform::fileSystem().freeBytes(root()), -1)) +
           ",\"items\":[" + items + "]}";
}

// Everything in a folder, each with its path (p) and size (s; folders none);
// what the catalogue says it is (t, k): a game's WAD by itself, a pack or a
// mod by its folder; new since the page was opened (n); not to be touched
// (x: a game, or a folder with one).
void UploadServer::listFolder(const std::string& folder, int depth, std::string& out) const
{
    for (const auto& e : platform::fileSystem().listWithSizes(root() + folder)) {
        const bool isFolder = e.name.back() == '/';
        const std::string name = isFolder ? e.name.substr(0, e.name.size() - 1) : e.name;
        if (name.empty() || name[0] == '.' || endsWith(name, kPartSuffix))
            continue;
        const std::string path = folder + name;
        const std::string own = lower(path);
        std::string title, kind;
        int more = 0;
        for (const Known& k : known_) {
            std::string at = lower(k.path);
            if (!k.keep && at.rfind('/') != std::string::npos)
                at.resize(at.rfind('/'));
            if (at != own || k.title == title)
                continue;
            if (title.empty()) {
                title = k.title;
                kind = k.kind;
            } else {
                ++more;
            }
        }
        if (more)
            title += " + " + std::to_string(more) + " MORE";
        out += (out.empty() ? "{\"p\":" : ",{\"p\":") + quoted(path);
        if (!isFolder)
            out += ",\"s\":" + std::to_string(std::max<std::int64_t>(e.size, 0));
        if (!title.empty())
            out += ",\"t\":" + quoted(title) + ",\"k\":" + quoted(kind);
        if (arrived_.count(own))
            out += ",\"n\":1";
        if (kept(path))
            out += ",\"x\":1";
        out += "}";
        if (isFolder && depth < kDeepest)
            listFolder(path + "/", depth + 1, out);
    }
}

bool UploadServer::isFolder(const std::string& path)
{
    // (A folder is told from a file by its name in its folder's listing.)
    const std::size_t slash = path.rfind('/');
    const std::string folder = slash == std::string::npos ? "" : path.substr(0, slash + 1);
    const std::string name = path.substr(folder.size()) + "/";
    const std::vector<std::string> there = platform::fileSystem().list(root() + folder);
    return std::any_of(there.begin(), there.end(), [&name](const std::string& n) {
        return strcasecmp(n.c_str(), name.c_str()) == 0;
    });
}

void UploadServer::beginGet(Connection& c, const std::string& path)
{
    if (!UploadPathOk(path) || isFolder(path)) {
        answer(c, 404, "text/plain", "NOT HERE");
        return;
    }
    if (kept(path)) {
        answer(c, 409, "text/plain", "THAT IS ONE OF YOUR GAMES: IT STAYS HERE");
        return;
    }
    const std::int64_t size = platform::fileSystem().fileSize(root() + path);
    c.file = platform::fileSystem().open(root() + path, platform::File::Mode::Read);
    if (!c.file || size < 0) {
        c.file.reset();
        answer(c, 404, "text/plain", "NOT HERE");
        return;
    }
    char head[400];
    std::snprintf(head, sizeof(head),
                  "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n"
                  "Content-Length: %lld\r\nContent-Disposition: attachment; "
                  "filename=\"%s\"\r\nCache-Control: no-store\r\n"
                  "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",
                  static_cast<long long>(size), path.substr(path.rfind('/') + 1).c_str());
    c.out = head;
    c.sent = 0;
    c.length = size;
    c.got = 0;
    c.state = Connection::State::Answer;
}

void UploadServer::makeFolder(Connection& c, const std::string& path)
{
    auto& files = platform::fileSystem();
    if (!UploadPathOk(path + "/x.wad")) { // (files fit in it)
        answer(c, 400, "text/plain", "NOT A NAME FOR A FOLDER HERE");
    } else if (files.exists(root() + path)) {
        answer(c, 409, "text/plain", "THAT NAME IS TAKEN");
    } else if (!files.makeDirectory(root() + path + "/")) {
        answer(c, 507, "text/plain", "THE MEMORY STICK DID NOT TAKE IT");
    } else {
        answer(c, 200, "text/plain", "OK");
    }
}

void UploadServer::move(Connection& c, const std::string& from, const std::string& to)
{
    auto& files = platform::fileSystem();
    if (!UploadPathOk(from) || !files.exists(root() + from)) {
        answer(c, 404, "text/plain", "NOT HERE");
        return;
    }
    const bool folder = isFolder(from);
    // (A file stays the kind it is: no WAD made of what is none, nor hidden.)
    const auto kindOf = [](const std::string& path) {
        const std::size_t dot = path.rfind('.');
        return dot == std::string::npos || path.find('/', dot) != std::string::npos
                   ? std::string()
                   : lower(path.substr(dot));
    };
    if (!UploadPathOk(folder ? to + "/x.wad" : to) || (!folder && kindOf(from) != kindOf(to)) ||
        lower(to).compare(0, from.size() + 1, lower(from) + "/") == 0) {
        answer(c, 400, "text/plain", "IT CANNOT GO THERE");
        return;
    }
    if (kept(from) || receiving_) {
        answer(c, 409, "text/plain",
               receiving_ ? "A FILE IS ARRIVING" : "THAT IS ONE OF YOUR GAMES: IT STAYS THERE");
        return;
    }
    const std::size_t slash = to.rfind('/');
    if (slash != std::string::npos && !isFolder(to.substr(0, slash))) {
        answer(c, 404, "text/plain", "NO SUCH FOLDER");
        return;
    }
    if (lower(from) != lower(to) && files.exists(root() + to)) {
        answer(c, 409, "text/plain", "THAT NAME IS TAKEN");
        return;
    }
    if (!files.rename(root() + from, root() + to) || !files.exists(root() + to)) {
        I_Printf("upload: %s could not be moved to %s\n", from.c_str(), to.c_str());
        answer(c, 507, "text/plain", "THE MEMORY STICK COULD NOT MOVE IT");
        return;
    }
    changed_ = true;
    I_Printf("upload: %s is %s now\n", from.c_str(), to.c_str());
    answer(c, 200, "text/plain", "OK");
}

void UploadServer::beginPut(Connection& c, const std::string& path, std::int64_t length)
{
    auto& files = platform::fileSystem();
    if (!UploadPathOk(path) || !UploadFileOk(path) || length < 0) {
        answer(c, 400, "text/plain", "NOT A FILE THE GAME READS");
        return;
    }
    if (kept(path)) {
        answer(c, 409, "text/plain", "THAT IS ONE OF YOUR GAMES: NOT REPLACED");
        return;
    }
    if (receiving_) {
        answer(c, 409, "text/plain", "ANOTHER FILE IS ARRIVING");
        return;
    }
    if (const std::int64_t free = files.freeBytes(root());
        free >= 0 && length + kSpareBytes > free) {
        answer(c, 507, "text/plain", "NOT ENOUGH SPACE ON THE MEMORY STICK");
        return;
    }
    for (std::size_t at = path.find('/'); at != std::string::npos; at = path.find('/', at + 1))
        files.makeDirectory(root() + path.substr(0, at + 1));
    c.path = root() + path;
    c.file = files.open(c.path + kPartSuffix, platform::File::Mode::Write);
    if (!c.file) {
        answer(c, 507, "text/plain", "THE MEMORY STICK DID NOT TAKE IT");
        return;
    }
    changed_ = true; // (its folder, if nothing else)
    c.length = length;
    c.got = 0;
    c.state = Connection::State::Body;
    receiving_ = &c;
    buffered_ = 0;
    file_ = path.substr(path.rfind('/') + 1);
    I_Printf("upload: %s (%lld bytes)\n", path.c_str(), static_cast<long long>(length));
}

bool UploadServer::takeBody(Connection& c, const char* data, std::size_t size)
{
    size = static_cast<std::size_t>(
        std::min<std::int64_t>(static_cast<std::int64_t>(size), c.length - c.got));
    c.got += static_cast<std::int64_t>(size);
    while (size > 0) {
        const std::size_t n = std::min(size, buffer_.size() - buffered_);
        std::memcpy(&buffer_[buffered_], data, n);
        buffered_ += n;
        data += n;
        size -= n;
        if (buffered_ == buffer_.size()) {
            if (c.file->write(buffer_.data(), buffered_) != buffered_)
                return false;
            buffered_ = 0;
        }
    }
    if (c.got < c.length)
        return true;
    if (buffered_ && c.file->write(buffer_.data(), buffered_) != buffered_)
        return false;
    endPut(c);
    return true;
}

void UploadServer::endPut(Connection& c)
{
    auto& files = platform::fileSystem();
    c.file.reset(); // (closed first)
    receiving_ = nullptr;
    c.unread = false;
    files.remove(c.path);
    if (files.fileSize(c.path + kPartSuffix) != c.length ||
        !files.rename(c.path + kPartSuffix, c.path)) {
        files.remove(c.path + kPartSuffix);
        I_Printf("upload: %s could not be kept\n", c.path.c_str());
        answer(c, 507, "text/plain", "THE MEMORY STICK DID NOT KEEP IT");
        return;
    }
    ++taken_;
    // (Its folder, or the file itself: new since the page was opened.)
    const std::string path = lower(c.path.substr(root().size()));
    const std::size_t slash = path.rfind('/');
    arrived_.insert(slash == std::string::npos ? path : path.substr(0, slash));
    answer(c, 200, "text/plain", "OK");
}

void UploadServer::dropPut(Connection& c)
{
    c.file.reset();
    platform::fileSystem().remove(c.path + kPartSuffix);
    receiving_ = nullptr;
    I_Printf("upload: %s stopped at %lld of %lld bytes\n", c.path.c_str(),
             static_cast<long long>(c.got), static_cast<long long>(c.length));
}

bool UploadServer::removeTree(const std::string& path, int depth)
{
    auto& files = platform::fileSystem();
    if (path.back() == '/' && depth <= kDeepest + 1)
        for (const std::string& name : files.list(path))
            if (!removeTree(path + name, depth + 1))
                return false;
    return files.remove(path);
}

void UploadServer::remove(Connection& c, const std::string& path)
{
    auto& files = platform::fileSystem();
    if (!UploadPathOk(path) || !files.exists(root() + path)) {
        answer(c, 404, "text/plain", "NOT HERE");
        return;
    }
    if (kept(path) || receiving_) {
        answer(c, 409, "text/plain",
               receiving_ ? "A FILE IS ARRIVING" : "THAT IS ONE OF YOUR GAMES: NOT DELETED");
        return;
    }
    changed_ = true;
    if (!removeTree(root() + path + (isFolder(path) ? "/" : ""), 0)) {
        answer(c, 507, "text/plain", "NOT ALL OF IT COULD BE DELETED");
        return;
    }
    I_Printf("upload: %s deleted\n", path.c_str());
    answer(c, 200, "text/plain", "OK");
}

} // namespace engine::launcher
