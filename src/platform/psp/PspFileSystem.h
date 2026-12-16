// SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine's files (platform::FileSystem) on the PSP: the reads layer
// (read-ahead, reopening after sleep, long reads in the background), over
// SceIo, the official file calls wrapped.
//
#pragma once

#include "../Platform.h"

namespace psp {

class PspFileSystem final : public platform::FileSystem
{
public:
    // `executablePath` is argv[0], e.g. "ms0:/PSP/GAME/DOOM/EBOOT.PBP".
    explicit PspFileSystem(const char* executablePath);

    std::unique_ptr<platform::File> open(const std::string& path,
                                         platform::File::Mode mode) override;
    bool exists(const std::string& path) override;
    std::int64_t modifiedTime(const std::string& path) override;
    std::int64_t fileSize(const std::string& path) override;
    bool makeDirectory(const std::string& path) override;
    bool remove(const std::string& path) override;
    bool rename(const std::string& from, const std::string& to) override;
    std::int64_t freeBytes(const std::string& path) override;
    std::vector<std::string> list(const std::string& path) override;
    std::vector<Entry> listWithSizes(const std::string& path) override;
    void setReadWait(void (*wait)()) override;
    const std::string& dataDirectory() const override { return dataDir_; }
    const std::string& programDirectory() const override { return programDir_; }
    const std::string& saveDirectory() const override { return saveDir_; }
    std::vector<std::string> formerSaveDirectories() const override;

private:
    std::string programDir_;    // the EBOOT's folder
    std::string dataDir_;       // its WADS/
    std::string saveDir_;       // PSP/PSPDOOM/
    std::string formerSaveDir_; // where older versions kept saveDir_'s files
};

} // namespace psp
