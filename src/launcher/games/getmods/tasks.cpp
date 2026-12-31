// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/getmods/tasks.h"

#include "sys/i_system.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>

namespace engine::launcher {

namespace {

constexpr std::int64_t kZipMost = 60 * 1000 * 1000;
constexpr std::int64_t kAnswerMost = 1000 * 1000;

// Where a mod's ZIP waits while it is fetched and unpacked.
std::string zipPath()
{
    return platform::fileSystem().saveDirectory() + "getmods.zip";
}

std::string hex(const Sha1Digest& digest)
{
    std::string text;
    for (const std::uint8_t b : digest) {
        char two[3];
        std::snprintf(two, sizeof(two), "%02x", b);
        text += two;
    }
    return text;
}

std::string targetOn(const ArchiveMirror& mirror, const ArchiveMod& mod)
{
    std::string target = mirror.path;
    for (const char c : mod.file) // (its folders' slashes stay)
        target += c == '/' ? std::string("/") : UrlEncoded(std::string(1, c));
    return target;
}

} // namespace

void RemoveUnfinishedDownload()
{
    if (platform::fileSystem().exists(zipPath()))
        platform::fileSystem().remove(zipPath());
}

static std::string detailsPath(int id)
{
    return platform::fileSystem().saveDirectory() + "READMES/" + std::to_string(id) + ".txt";
}

bool ReadKeptDetails(int id, ModDetails& details)
{
    auto file = platform::fileSystem().open(detailsPath(id), platform::File::Mode::Read);
    if (!file || file->size() <= 0 || file->size() > kAnswerMost)
        return false;
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    return file->readExact(text.data(), text.size()) && UnpackDetails(text, details);
}

void KeepDetails(int id, const ModDetails& details)
{
    auto& files = platform::fileSystem();
    files.makeDirectory(files.saveDirectory() + "READMES/");
    const std::string text = PackDetails(details);
    auto file = files.open(detailsPath(id), platform::File::Mode::Write);
    const bool whole = file && file->write(text.data(), text.size()) == text.size();
    file.reset();
    if (!whole)
        files.remove(detailsPath(id));
}

// --- A mod --------------------------------------------------------------------

bool ModTask::failed(const std::string& why)
{
    error = why;
    I_Printf("get mods: %s: %s\n", mod.file.c_str(), why.c_str());
    return false;
}

void ModTask::connect()
{
    const ArchiveMirror& from = kArchiveMirrors[mirror_];
    get_.reset();
    zip_ = platform::fileSystem().open(zipPath(), platform::File::Mode::Write);
    sha_ = Sha1();
    began_ = platform::system().microseconds();
    stage = Connecting;
    got = 0;
    I_Printf("get mods: %s from %s\n", mod.file.c_str(), from.host);
    get_ = std::make_unique<HttpGet>(
        platform::network()->connect(from.host, 443, true), from.host, targetOn(from, mod),
        [this](const char* data, std::size_t size) {
            sha_.update(data, size);
            return zip_ && zip_->write(data, size) == size;
        },
        kZipMost);
}

bool ModTask::fetch(std::uint32_t micros)
{
    if (!get_)
        connect();
    const HttpGet::State state = get_->poll(micros);
    const std::int64_t all = get_->length() > 0 ? get_->length() : mod.size;
    got = static_cast<std::uint32_t>(get_->got());
    whole = static_cast<std::uint32_t>(std::max<std::int64_t>(all, 0));
    percent = all > 0 ? static_cast<int>(std::min<std::int64_t>(get_->got() * 100 / all, 100)) : 0;
    if (get_->got() > 0)
        stage = Fetching;
    if (state == HttpGet::State::Working)
        return true;
    zip_.reset();
    if (state == HttpGet::State::Failed) {
        const std::string why = get_->error();
        I_Printf("get mods: %s: %s\n", kArchiveMirrors[mirror_].host, why.c_str());
        get_.reset();
        if (platform::fileSystem().freeBytes(zipPath()) != 0 && why != "TOO BIG" &&
            ++mirror_ < std::size(kArchiveMirrors))
            return true;
        return failed("NOT FETCHED: " + why);
    }
    const std::uint64_t ms = (platform::system().microseconds() - began_) / 1000 + 1;
    I_Printf("get mods: %u KB in %u.%u s\n", static_cast<unsigned>(got / 1024),
             static_cast<unsigned>(ms / 1000), static_cast<unsigned>(ms / 100 % 10));
    get_.reset();
    // (Not the file that was checked: a newer one, most likely. It is looked
    // at as any other then.)
    if (mod.checked && hex(sha_.finish()) != mod.sha1)
        I_Printf("get mods: %s is not the file that was checked\n", mod.file.c_str());
    std::string title = mod.title;
    title.erase(std::remove(title.begin(), title.end(), '#'), title.end());
    install_ = std::make_unique<ZipInstall>(zipPath(), mod.folder(), title);
    percent = 0;
    stage = Unpacking;
    return true;
}

bool ModTask::step(std::uint32_t micros)
{
    if (!install_)
        return fetch(micros);
    const ZipInstall::State state = install_->step(micros);
    percent = install_->percent();
    if (percent >= 100)
        stage = Checking;
    if (state == ZipInstall::State::Working)
        return true;
    if (state == ZipInstall::State::Failed)
        return failed(install_->error());
    good = true;
    return false;
}

void ModTask::release()
{
    get_.reset();
    zip_.reset();
    install_.reset(); // (not done: what it put there goes again)
    platform::fileSystem().remove(zipPath());
}

// --- The archive asked ----------------------------------------------------------

bool AskTask::step(std::uint32_t micros)
{
    if (at_ == targets_.size())
        return false;
    if (!get_) {
        std::string& answer = answers[at_];
        get_ = std::make_unique<HttpGet>(
            platform::network()->connect(kArchiveHost, 443, true), kArchiveHost, targets_[at_],
            [&answer](const char* data, std::size_t size) {
                answer.append(data, size);
                return true;
            },
            kAnswerMost);
    }
    const HttpGet::State state = get_->poll(micros);
    if (state == HttpGet::State::Working)
        return true;
    if (state == HttpGet::State::Failed) {
        answers[at_].clear();
        if (at_ == 0) {
            error = get_->error();
            return false;
        }
    }
    get_.reset();
    return ++at_ < targets_.size();
}

// --- A picture ----------------------------------------------------------------

PictureTask::PictureTask(std::string key_, std::string kept, std::vector<std::string> wads,
                         ArchiveMod mod, bool online, std::vector<std::uint8_t> playpal)
    : key(std::move(key_)), kept_(std::move(kept)), wads_(std::move(wads)), mod_(std::move(mod)),
      multiplayer_(online), playpal_(std::move(playpal))
{}

bool PictureTask::step(std::uint32_t micros)
{
    if (!get_) {
        if (mirror_ == 0) {
            if (!kept_.empty() && ReadKeptPicture(kept_, picture))
                return false;
            picture = PictureOf(wads_, playpal_);
            if (!picture.empty()) {
                if (!kept_.empty())
                    KeepPicture(kept_, picture);
                return false;
            }
        }
        const PicturePlace& place = mod_.picture;
        if (place.bytes == 0)
            return false;
        if (!multiplayer_ || mirror_ >= std::size(kArchiveMirrors)) {
            unreached = true;
            return false;
        }
        const ArchiveMirror& from = kArchiveMirrors[mirror_++];
        stream_ = std::make_unique<PictureStream>(place, playpal_);
        get_ = std::make_unique<HttpGet>(
            platform::network()->connect(from.host, 443, true), from.host, targetOn(from, mod_),
            [this](const char* data, std::size_t size) { return stream_->take(data, size); },
            place.bytes, HttpGet::Range{place.entry, place.bytes, mod_.size});
    }
    const HttpGet::State state = get_->poll(micros);
    if (state == HttpGet::State::Working)
        return true;
    if (state == HttpGet::State::Failed) {
        I_Printf("get mods: no picture of %s: %s\n", mod_.file.c_str(), get_->error().c_str());
        get_.reset();
        return true; // (the next mirror)
    }
    picture = stream_->picture();
    I_Printf("get mods: picture of %s%s (%u KB)\n", mod_.file.c_str(),
             picture.empty() ? ": not one" : "", static_cast<unsigned>(mod_.picture.bytes / 1024));
    if (!picture.empty() && !kept_.empty())
        KeepPicture(kept_, picture);
    return false;
}

void PictureTask::release()
{
    get_.reset();
    stream_.reset();
}

} // namespace engine::launcher
