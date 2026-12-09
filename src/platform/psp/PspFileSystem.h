// SPDX-License-Identifier: GPL-2.0-or-later
//
// File access through the native sceIo API.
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
    bool makeDirectory(const std::string& path) override;
    bool remove(const std::string& path) override;
    std::vector<std::string> list(const std::string& path) override;
    const std::string& dataDirectory() const override { return dataDir_; }
    const std::string& programDirectory() const override { return programDir_; }
    const std::string& saveDirectory() const override { return saveDir_; }

private:
    // The files earlier versions kept in `from` moved here (once).
    void moveOldFiles(const std::string& from);
    bool moveFile(const std::string& from, const std::string& to);

    std::string programDir_; // the EBOOT's folder
    std::string dataDir_;    // its WADS/
    std::string saveDir_;
};

} // namespace psp
