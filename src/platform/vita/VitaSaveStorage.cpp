// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaSaveStorage.h"

namespace vita {

void VitaSaveStorage::setGame(const std::string& id, const std::string& /*title*/)
{
    gameId_ = id;
}

std::string VitaSaveStorage::folder() const
{
    return files_.saveDirectory() + "SAVES/" + (gameId_.empty() ? "DOOM" : gameId_) + "/";
}

std::string VitaSaveStorage::path(int slot) const
{
    return folder() + "SLOT" + std::to_string(slot) + ".DSG";
}

bool VitaSaveStorage::write(int slot, const std::vector<std::uint8_t>& data,
                            const Labels& /*labels*/)
{
    files_.makeDirectory(files_.saveDirectory() + "SAVES/");
    files_.makeDirectory(folder());
    // Written beside the old one, then put in its place: a save cut short
    // (the battery out) leaves the one before.
    const std::string to = path(slot), part = to + ".NEW";
    {
        auto f = files_.open(part, platform::File::Mode::Write);
        if (!f || f->write(data.data(), data.size()) != data.size())
            return false;
    }
    files_.remove(to);
    return files_.rename(part, to);
}

bool VitaSaveStorage::read(int slot, std::vector<std::uint8_t>& data)
{
    auto f = files_.open(path(slot), platform::File::Mode::Read);
    if (!f)
        return false;
    const std::int64_t size = f->size();
    if (size <= 0)
        return false;
    data.resize(static_cast<std::size_t>(size));
    return f->readExact(data.data(), data.size());
}

bool VitaSaveStorage::remove(int slot)
{
    return files_.remove(path(slot));
}

} // namespace vita
