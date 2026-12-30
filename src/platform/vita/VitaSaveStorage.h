// SPDX-License-Identifier: GPL-2.0-or-later
//
// Saved games as files: ux0:data/DOOM/SAVES/<game>/SLOT<n>.DSG. (The
// PSP's are system saves with a title and picture; here the game's own
// slot menu is all there is.)
//
#pragma once

#include "../Platform.h"

namespace vita {

class VitaSaveStorage final : public platform::SaveStorage
{
public:
    explicit VitaSaveStorage(platform::FileSystem& files) : files_(files) {}

    void setGame(const std::string& id, const std::string& title) override;
    bool write(int slot, const std::vector<std::uint8_t>& data, const Labels& labels) override;
    bool read(int slot, std::vector<std::uint8_t>& data) override;
    bool remove(int slot) override;

private:
    std::string folder() const;
    std::string path(int slot) const;

    platform::FileSystem& files_;
    std::string gameId_;
};

} // namespace vita
