// SPDX-License-Identifier: GPL-2.0-or-later
//
// ADD MODS' web server: a page (page.h) for a browser on the same Wi-Fi,
// and what it asks for: the data directory (WADS/) as a file manager's.
//
//   GET  /                      the page
//   GET  /api/art               its graphics (art.h)
//   GET  /api/list              everything there (JSON)
//   GET  /api/get?path=A/B      a file
//   POST /api/put?path=A/B      the request's body, as that file
//   POST /api/mkdir?path=A      a folder
//   POST /api/move?path=A&to=B  a new name, or another folder
//   POST /api/delete?path=A     a file, or a folder with all in it
//
// It has no password, so it is kept small: only while its screen is open;
// only the data directory, and only the kinds of file the game reads put
// there; the games (IWADs) left as they are: not replaced, moved, deleted
// nor sent. Other websites open in that
// browser cannot use it: a request must name this console as its host, and
// a change must carry a header such a site may not send.
//
// No thread and no waiting: poll(), from the launcher's loop, does what can
// be done now. A file arrives under another name (kPartSuffix) and gets its
// own once whole.
//
#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace engine::launcher {

// A path from the browser, under the data directory ("SCYTHE/SCYTHE.WAD"):
// whether it is one to take. No way out of it, no hidden name, nothing a
// Memory Stick cannot have, not too deep or long.
bool UploadPathOk(const std::string& path);
// A file the game reads (.wad, .deh, .bex, .txt).
bool UploadFileOk(const std::string& path);

class UploadServer
{
public:
    // What the launcher knows of the files there (the catalogue's).
    struct Known
    {
        std::string path;  // under the data directory
        std::string title; // "SCYTHE"
        std::string kind;  // "game", "maps", "mod"
        bool keep = false; // a game's own WAD: neither replaced nor deleted
    };

    // `host`: the address the page is at, as a browser names it
    // ("192.168.1.5", "192.168.1.5:8080").
    UploadServer(std::unique_ptr<platform::StreamListener> listener, std::string host,
                 std::vector<Known> known, std::function<std::string()> art = {});
    ~UploadServer();
    UploadServer(const UploadServer&) = delete;
    UploadServer& operator=(const UploadServer&) = delete;

    // Does what there is to do, for at most about `micros`.
    void poll(std::uint32_t micros);

    // A file arriving: its name (the last one's, after), how far (0-100).
    bool busy() const { return receiving_ != nullptr; }
    const std::string& file() const { return file_; }
    int percent() const;
    // Files taken, and whether anything in the data directory changed.
    int taken() const { return taken_; }
    bool changed() const { return changed_; }
    // Somebody has opened the page.
    bool visited() const { return visited_; }

private:
    struct Connection;

    bool step(Connection& c); // whether anything moved
    void answer(Connection& c, int code, const char* type, const std::string& body);
    void request(Connection& c);
    std::string listing() const;
    void listFolder(const std::string& folder, int depth, std::string& out) const;
    void beginGet(Connection& c, const std::string& path);
    void makeFolder(Connection& c, const std::string& path);
    void move(Connection& c, const std::string& from, const std::string& to);
    static bool isFolder(const std::string& path);
    void beginPut(Connection& c, const std::string& path, std::int64_t length);
    bool takeBody(Connection& c, const char* data, std::size_t size);
    void endPut(Connection& c);
    void dropPut(Connection& c);
    void remove(Connection& c, const std::string& path);
    bool removeTree(const std::string& path, int depth);
    bool kept(const std::string& path) const;
    void sweepParts(const std::string& folder, int depth);

    std::unique_ptr<platform::StreamListener> listener_;
    std::string host_;
    std::vector<Known> known_;
    std::function<std::string()> makeArt_; // (made once, as first asked for)
    std::string art_;
    std::vector<std::unique_ptr<Connection>> connections_;
    Connection* receiving_ = nullptr; // whose file arrives (one at a time)
    std::vector<char> buffer_;        // received, not written yet
    std::size_t buffered_ = 0;
    std::string file_;
    int taken_ = 0;
    std::set<std::string> arrived_; // the mods new since the page was opened
    bool changed_ = false;
    bool visited_ = false;
};

} // namespace engine::launcher
