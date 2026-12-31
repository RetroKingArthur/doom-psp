// SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine's files on the Vita: everything in ux0:data/DOOM/, the WADs
// (and mods) in WADS/ there, the program's own files (settings, saves,
// logs in DEBUG/) beside them. (The app's own folder, app0:, is read-only.)
//
#pragma once

#include "../Platform.h"

namespace vita {

class VitaFileSystem final : public platform::FileSystem
{
public:
    VitaFileSystem();

    std::unique_ptr<platform::File> open(const std::string& path,
                                         platform::File::Mode mode) override;
    bool exists(const std::string& path) override;
    std::int64_t modifiedTime(const std::string& path) override;
    std::int64_t fileSize(const std::string& path) override;
    bool makeDirectory(const std::string& path) override;
    bool remove(const std::string& path) override;
    bool rename(const std::string& from, const std::string& to) override;
    std::vector<std::string> list(const std::string& path) override;
    const std::string& dataDirectory() const override { return dataDir_; }
    const std::string& programDirectory() const override { return programDir_; }
    const std::string& saveDirectory() const override { return programDir_; }

private:
    std::string programDir_ = "ux0:data/DOOM/";
    std::string dataDir_ = "ux0:data/DOOM/WADS/";
};

} // namespace vita
