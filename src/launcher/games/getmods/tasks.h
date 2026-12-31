// SPDX-License-Identifier: GPL-2.0-or-later
//
// What GET MODS has done while the player looks around (getmods/worker): a
// mod fetched and unpacked, a search answered, a picture fetched or made.
//
#pragma once

#include "launcher/games/getmods/archive.h"
#include "launcher/games/getmods/http.h"
#include "launcher/games/getmods/picture.h"
#include "launcher/games/getmods/worker.h"
#include "launcher/games/getmods/zip_install.h"
#include "net/sha1.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::launcher {

// The mod's ZIP from the archive's mirrors (the next one, if there was
// trouble), then into WADS/.
class ModTask final : public WorkerTask
{
public:
    enum Stage
    {
        Connecting,
        Fetching,
        Unpacking,
        Checking, // (all unpacked: looked at)
    };

    explicit ModTask(ArchiveMod wanted) : mod(std::move(wanted)) {}
    bool step(std::uint32_t micros) override;
    void release() override;

    const ArchiveMod mod;
    // While it works:
    std::atomic<int> stage{Connecting}, percent{0};
    std::atomic<std::uint32_t> got{0}, whole{0}; // bytes
    // Once it is over:
    bool good = false;
    std::string error;

private:
    void connect();
    bool fetch(std::uint32_t micros);
    bool failed(const std::string& why); // (false, to return)

    std::size_t mirror_ = 0; // of kArchiveMirrors
    std::uint64_t began_ = 0;
    std::unique_ptr<HttpGet> get_;
    std::unique_ptr<platform::File> zip_;
    Sha1 sha_;
    std::unique_ptr<ZipInstall> install_;
};

// The archive asked (archive.h: SearchTarget, DetailsTarget), one thing
// after the other. The first not answered: an error; another: left "".
class AskTask final : public WorkerTask
{
public:
    explicit AskTask(std::vector<std::string> wanted)
        : answers(wanted.size()), targets_(std::move(wanted))
    {}
    bool step(std::uint32_t micros) override;
    void release() override { get_.reset(); }

    std::vector<std::string> answers; // once it is over
    std::string error;                // ("": answered)

private:
    std::vector<std::string> targets_;
    std::size_t at_ = 0;
    std::unique_ptr<HttpGet> get_;
};

// A mod's picture: the one kept, else out of its files here, else (`online`)
// the part of its ZIP with it.
class PictureTask final : public WorkerTask
{
public:
    // `key`: what the caller knows it by. `kept`: its name among the kept
    // ones ("": not kept). `playpal`: the game's, for one without its own.
    PictureTask(std::string key, std::string kept, std::vector<std::string> wads, ArchiveMod mod,
                bool online, std::vector<std::uint8_t> playpal);
    bool step(std::uint32_t micros) override;
    void release() override;

    const std::string key;
    ModPicture picture;     // once it is over (empty: there is none)
    bool unreached = false; // (empty: the server did not answer; another time)

private:
    std::string kept_;
    std::vector<std::string> wads_;
    ArchiveMod mod_;
    bool multiplayer_;
    std::vector<std::uint8_t> playpal_;
    std::size_t mirror_ = 0;
    std::unique_ptr<PictureStream> stream_;
    std::unique_ptr<HttpGet> get_;
};

// A mod's reviews and readme kept (READMES/<id>.txt in the save directory).
bool ReadKeptDetails(int id, ModDetails& details);
void KeepDetails(int id, const ModDetails& details);

// A download's leftovers (the program ended during one).
void RemoveUnfinishedDownload();

} // namespace engine::launcher
