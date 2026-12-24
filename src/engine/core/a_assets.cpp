// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/a_assets.h"

#include "platform/Platform.h"

namespace engine::assets {

namespace {

struct BuiltinFile
{
    const char* name;
    const unsigned char* data;
    std::size_t size;
};

// cmake/Assets.cmake's files (cmake/EmbedFile.cmake): kBuiltinFiles.
#include "assets.inc"

} // namespace

Bytes builtin(std::string_view name)
{
    for (const BuiltinFile& f : kBuiltinFiles)
        if (name == f.name)
            return {f.data, f.size};
    return {};
}

std::vector<std::string> builtinNames(std::string_view folder)
{
    std::vector<std::string> names;
    for (const BuiltinFile& f : kBuiltinFiles) {
        const std::string_view name = f.name;
        if (name.size() > folder.size() && name.substr(0, folder.size()) == folder &&
            name.find('/', folder.size()) == std::string_view::npos)
            names.emplace_back(name.substr(folder.size()));
    }
    return names;
}

std::string replacementPath(std::string_view name)
{
    return platform::fileSystem().programDirectory() + "ART/" + std::string(name);
}

Bytes read(std::string_view name, std::vector<std::uint8_t>& storage, bool* replaced)
{
    if (replaced)
        *replaced = false;
    if (auto file =
            platform::fileSystem().open(replacementPath(name), platform::File::Mode::Read)) {
        const std::int64_t size = file->size();
        if (size > 0) {
            storage.resize(static_cast<std::size_t>(size));
            if (file->read(storage.data(), storage.size()) == storage.size()) {
                if (replaced)
                    *replaced = true;
                return {storage.data(), storage.size()};
            }
        }
    }
    return builtin(name);
}

} // namespace engine::assets
