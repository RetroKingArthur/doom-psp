// SPDX-License-Identifier: GPL-2.0-or-later
//
// The PSP's file API (the official sceIo calls), wrapped and nothing more:
// no buffering, no retries, no policy. The one place the game calls sceIo.
//
// Above it, the reads (PspFileSystem: read-ahead blocks, files reopened
// after sleep, long reads in the background with the screen kept moving;
// the log's writes in PspSystem); above those, the engine, through
// platform::File and platform::FileSystem.
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace psp::sceio {

// An open file (sceIo's SceUID); negative: none.
using Handle = int;

enum class Open
{
    Read,   // reading
    Create, // writing, made or emptied
    Write,  // writing, kept as it is (a file reopened after sleep)
    Append, // writing at its end, made if missing
};
Handle open(const std::string& path, Open how);
void close(Handle file);

enum class From
{
    Start,
    Current,
    End,
};
// The new position; negative: failed.
std::int64_t seek(Handle file, std::int64_t offset, From from = From::Start);
// Bytes read or written; negative: failed.
int read(Handle file, void* dst, std::size_t bytes);
int write(Handle file, const void* src, std::size_t bytes);

// A read in the background (sceIoReadAsync): started (false: it could not
// be), then asked after until done. One at a time a file; `dst` untouched
// until then.
bool readAsync(Handle file, void* dst, std::size_t bytes);
enum class Poll
{
    Busy,
    Done, // `bytes`: how many were read
    Failed,
};
Poll pollAsync(Handle file, std::int64_t& bytes);

// What the system says of a file or folder (sceIoGetstat, or a listing's).
struct Stat
{
    bool directory = false;
    std::int64_t size = -1;
    std::int64_t modified = 0; // a number growing with the time (0: unknown)
};
bool stat(const std::string& path, Stat& out);

// A folder's entries, "." and ".." left out (false: it cannot be read).
struct Entry
{
    std::string name;
    Stat stat;
};
bool list(const std::string& path, std::vector<Entry>& out);

bool makeDirectory(const std::string& path);
bool removeFile(const std::string& path);
bool removeDirectory(const std::string& path);
bool rename(const std::string& from, const std::string& to);

// The bytes free on the device `path` is on; negative: unknown.
std::int64_t freeBytes(const std::string& path);

// A device's control call without data (sceIoDevctl); its result.
int devctl(const char* device, unsigned command);

} // namespace psp::sceio
