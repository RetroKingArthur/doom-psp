// SPDX-License-Identifier: GPL-2.0-or-later
#include "SceIo.h"

#include <pspiofilemgr.h>

namespace psp::sceio {

namespace {

// (Packed in order: year, month, day, hour, minute, second, microsecond.)
std::int64_t packedTime(const ScePspDateTime& t)
{
    std::int64_t v = t.year;
    v = v * 13 + t.month;
    v = v * 32 + t.day;
    v = v * 24 + t.hour;
    v = v * 60 + t.minute;
    v = v * 60 + t.second;
    return v * 1000000 + t.microsecond;
}

Stat statOf(const SceIoStat& st)
{
    Stat s;
    s.directory = FIO_S_ISDIR(st.st_mode);
    s.size = st.st_size;
    s.modified = packedTime(st.sce_st_mtime);
    return s;
}

} // namespace

Handle open(const std::string& path, Open how)
{
    int flags = PSP_O_RDONLY;
    switch (how) {
    case Open::Read:
        break;
    case Open::Create:
        flags = PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC;
        break;
    case Open::Write:
        flags = PSP_O_WRONLY;
        break;
    case Open::Append:
        flags = PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND;
        break;
    }
    return sceIoOpen(path.c_str(), flags, 0777);
}

void close(Handle file)
{
    if (file >= 0)
        sceIoClose(file);
}

std::int64_t seek(Handle file, std::int64_t offset, From from)
{
    int whence = PSP_SEEK_SET;
    if (from == From::Current)
        whence = PSP_SEEK_CUR;
    else if (from == From::End)
        whence = PSP_SEEK_END;
    return sceIoLseek(file, offset, whence);
}

int read(Handle file, void* dst, std::size_t bytes)
{
    return sceIoRead(file, dst, static_cast<SceSize>(bytes));
}

int write(Handle file, const void* src, std::size_t bytes)
{
    return sceIoWrite(file, src, static_cast<SceSize>(bytes));
}

bool readAsync(Handle file, void* dst, std::size_t bytes)
{
    return sceIoReadAsync(file, dst, static_cast<SceSize>(bytes)) >= 0;
}

Poll pollAsync(Handle file, std::int64_t& bytes)
{
    SceInt64 result = -1;
    const int state = sceIoPollAsync(file, &result);
    if (state == 1)
        return Poll::Busy;
    if (state < 0 || result < 0)
        return Poll::Failed;
    bytes = result;
    return Poll::Done;
}

bool stat(const std::string& path, Stat& out)
{
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0)
        return false;
    out = statOf(st);
    return true;
}

bool list(const std::string& path, std::vector<Entry>& out)
{
    const SceUID dir = sceIoDopen(path.c_str());
    if (dir < 0)
        return false;
    SceIoDirent entry{};
    while (sceIoDread(dir, &entry) > 0) {
        const std::string name = entry.d_name;
        if (name != "." && name != "..")
            out.push_back({name, statOf(entry.d_stat)});
        entry = {};
    }
    sceIoDclose(dir);
    return true;
}

bool makeDirectory(const std::string& path)
{
    return sceIoMkdir(path.c_str(), 0777) >= 0;
}

bool removeFile(const std::string& path)
{
    return sceIoRemove(path.c_str()) >= 0;
}

bool removeDirectory(const std::string& path)
{
    return sceIoRmdir(path.c_str()) >= 0;
}

bool rename(const std::string& from, const std::string& to)
{
    return sceIoRename(from.c_str(), to.c_str()) >= 0;
}

std::int64_t freeBytes(const std::string& path)
{
    // (The Memory Stick's, and the PSP Go's storage's, sizes.)
    constexpr unsigned kGetCapacity = 0x02425818;
    struct
    {
        unsigned clusters, freeClusters, sectorsFree, sectorBytes, clusterSectors;
    } info{};
    void* where = &info;
    const std::string device = path.substr(0, path.find(':') + 1);
    if (sceIoDevctl(device.c_str(), kGetCapacity, &where, sizeof(where), nullptr, 0) < 0)
        return -1;
    return static_cast<std::int64_t>(info.freeClusters) * info.clusterSectors * info.sectorBytes;
}

int devctl(const char* device, unsigned command)
{
    return sceIoDevctl(device, command, nullptr, 0, nullptr, 0);
}

} // namespace psp::sceio
