// SPDX-License-Identifier: GPL-2.0-or-later
//
// A mod's ZIP put into a folder of its own in the data directory (WADS/):
// what the game reads of it (.wad, .deh, .bex, .txt), each file under another
// name until all of them are there, whole (CRC-32) and fit to play. A little
// at a time: step(), from the launcher's loop.
//
// The ZIP is a stranger's: no name of its own is trusted (only a file's last
// part is used, cleaned), no size (the unpacked data is counted).
//
#pragma once

#include "platform/Platform.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

class ZipInstall
{
public:
    enum class State
    {
        Working,
        Done,
        Failed,
    };

    // `zip`: the file (full path). `folder`: under the data directory,
    // "scythe". `title`: said in its doompsp.txt, if the ZIP brings none.
    ZipInstall(const std::string& zip, std::string folder, std::string title);
    ~ZipInstall(); // (not done: what it put there goes again)
    ZipInstall(const ZipInstall&) = delete;
    ZipInstall& operator=(const ZipInstall&) = delete;

    // Goes on for at most about `micros`.
    State step(std::uint32_t micros);

    int percent() const;
    const std::string& error() const { return error_; } // (Failed: why)

private:
    struct Entry
    {
        std::string name; // as it will be in the folder
        std::uint32_t crc = 0, packed = 0, size = 0, header = 0;
        int method = 0;
        bool wrapped = false; // a patch alone: put into a WAD (the launcher
                              // lists those; its lump DEHACKED)
    };
    struct Inflater;

    bool readDirectory();
    bool openNext();
    bool unpackSome();
    bool put(const char* data, std::size_t size);
    bool closeEntry();
    bool finish();
    bool fail(const std::string& why); // (false, to return)
    void undo();
    std::string partOf(const Entry& e) const;

    std::unique_ptr<platform::File> zip_;
    std::string folder_, title_;
    State state_ = State::Working;
    std::string error_;
    bool made_ = false; // (its folder was not there before)
    bool directoryRead_ = false;
    std::vector<Entry> entries_;
    std::size_t at_ = 0; // the entry being unpacked
    std::unique_ptr<platform::File> out_;
    std::unique_ptr<Inflater> inflater_;
    std::uint32_t left_ = 0;    // of its packed data
    std::uint32_t written_ = 0; // of its data
    std::uint32_t crc_ = 0;
    std::uint64_t total_ = 0, done_ = 0;
    std::vector<char> in_, unpacked_;
};

// Unfinished files' names end so (the page's uploads too: upload/server).
inline constexpr char kPartSuffix[] = ".wifi-part";

} // namespace engine::launcher
