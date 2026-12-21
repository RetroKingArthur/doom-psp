// SPDX-License-Identifier: GPL-2.0-or-later
//
// The cache on the Memory Stick (d_cache.h).
#include "game/d_cache.h"
#include "core/per_game.h"

#include "game/d_files.h"
#include "game/m_settings.h"
#include "core/m_argv.h"
#include "platform/Platform.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>

namespace engine {

namespace {

// "DCC2" ("DCCH" before the checksum: those files are made again).
constexpr std::uint32_t kMagic = 0x32434344;

// SETTINGS' CACHE: LIMIT (MB; 0: none).
std::int64_t budget()
{
    const int mb = M_Settings().cache_limit_mb;
    return mb <= 0 ? std::numeric_limits<std::int64_t>::max()
                   : static_cast<std::int64_t>(mb) * 1024 * 1024;
}

struct Header
{
    std::uint32_t magic = kMagic;
    std::uint32_t size = 0; // of the data after the header
    std::uint64_t key = 0;
    char kind[4] = {};
    std::uint32_t sum = 0; // of the data after the header (CacheChecksum)
};
static_assert(sizeof(Header) == 24, "a cache file's header");

CacheStats g_stats;
std::string g_game = "GAME"; // its folder (DC_SetGame)

std::string rootDir()
{
    return GameFiles::cacheFolder();
}

// The game's folder (CACHE/<game>/); ORDER.TXT names files by it.
std::string cacheDir()
{
    return rootDir() + g_game + "/";
}

// 8.3: the key's low 32 bits, the kind as the extension (the header holds
// the whole key).
std::string fileName(std::uint64_t key, const char* kind)
{
    char name[16];
    std::snprintf(name, sizeof name, "%08X.%.3s", static_cast<unsigned>(key & 0xffffffffU), kind);
    return name;
}

// A line of ORDER.TXT: "<game>/<file> <size>[ <label>]".
struct Entry
{
    std::string name;
    std::int64_t size = 0;
    std::string label;
};

// An entry's kind (its file's extension) and its label's parts (DC_Label).
std::string kindOf(const Entry& e)
{
    const std::size_t dot = e.name.rfind('.');
    return dot == std::string::npos ? std::string() : e.name.substr(dot + 1);
}
std::string whatOf(const std::string& label)
{
    return label.substr(0, label.find('@'));
}
std::string versionOf(const std::string& label)
{
    const std::size_t at = label.find('@');
    if (at == std::string::npos)
        return {};
    const std::size_t dot = label.find('.', at);
    return label.substr(at + 1, dot == std::string::npos ? std::string::npos : dot - at - 1);
}
std::string gameOf(const std::string& label) // (its game key, DC_Label's)
{
    const std::size_t at = label.find('@');
    const std::size_t dot = at == std::string::npos ? at : label.find('.', at);
    return dot == std::string::npos ? std::string() : label.substr(dot + 1);
}
std::string folderOf(const Entry& e)
{
    return e.name.substr(0, e.name.find('/') + 1);
}

std::string hex(std::uint64_t value, int digits)
{
    char text[24];
    std::snprintf(text, sizeof text, "%0*llX", digits, static_cast<unsigned long long>(value));
    return text;
}

// DC_RegisterKind: each kind's version, as hex ("" not registered).
struct KindVersion
{
    std::string kind;
    std::string version;
};
std::vector<KindVersion>& kinds()
{
    static std::vector<KindVersion> registered; // (filled by static initializers)
    return registered;
}
std::string currentVersion(const std::string& kind)
{
    for (const KindVersion& k : kinds())
        if (k.kind == kind)
            return k.version;
    return {};
}

void sweep(std::vector<Entry>& order);

// ORDER.TXT's files (none without it). `readable` false: it is there but
// could not be read, and its files must not be taken as unknown.
std::vector<Entry> readOrder(bool* readable = nullptr)
{
    std::vector<Entry> order;
    if (readable)
        *readable = true;
    const std::string path = rootDir() + "ORDER.TXT";
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file) {
        if (readable)
            *readable = !platform::fileSystem().exists(path);
        return order;
    }
    std::string text(static_cast<std::size_t>(std::max<std::int64_t>(file->size(), 0)), '\0');
    if (!file->readExact(text.data(), text.size())) {
        if (readable)
            *readable = false;
        return order;
    }
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const std::size_t space = line.find(' ');
        if (space == std::string::npos || space == 0)
            continue;
        char* stop = nullptr;
        errno = 0;
        const long long size = std::strtoll(line.c_str() + space + 1, &stop, 10);
        if (errno == 0 && stop != line.c_str() + space + 1 && size >= 0)
            order.push_back(
                {line.substr(0, space), size, *stop == ' ' ? std::string(stop + 1) : ""});
    }
    return order;
}

void writeOrder(const std::vector<Entry>& order)
{
    std::string text;
    for (const Entry& e : order)
        text.append(e.name)
            .append(" ")
            .append(std::to_string(e.size))
            .append(e.label.empty() ? "" : " ")
            .append(e.label)
            .append("\n");
    auto file = platform::fileSystem().open(rootDir() + "ORDER.TXT", platform::File::Mode::Write);
    if (file)
        file->write(text.data(), text.size());
}

// A file used, in the order (read: size < 0, its label kept; or written
// with `size` and `label`), replacing one kept before for the same thing,
// then the oldest let go past the budget. (Nothing else is checked as a
// game plays: preparing sweeps, DC_Sweep.)
void touchIn(std::vector<Entry>& order, const std::string& name, std::int64_t size,
             std::string label)
{
    auto& files = platform::fileSystem();
    for (auto it = order.begin(); it != order.end(); ++it)
        if (it->name == name) {
            if (size < 0) {
                size = it->size;
                if (label.empty())
                    label = it->label;
            }
            order.erase(it);
            break;
        }
    Entry entry{name, std::max<std::int64_t>(size, 0), std::move(label)};
    if (!entry.label.empty()) {
        // What it replaces: the same thing kept before, for other data or
        // by another build.
        const std::string kind = kindOf(entry);
        const std::string folder = folderOf(entry);
        const std::string what = whatOf(entry.label);
        for (auto it = order.begin(); it != order.end();)
            if (kindOf(*it) == kind && folderOf(*it) == folder && !it->label.empty() &&
                whatOf(it->label) == what) {
                files.remove(rootDir() + it->name);
                it = order.erase(it);
            } else {
                ++it;
            }
    }
    order.push_back(std::move(entry));
    std::int64_t total = 0;
    for (const Entry& e : order)
        total += e.size;
    while (total > budget() && order.size() > 1) {
        files.remove(rootDir() + order.front().name);
        total -= order.front().size;
        order.erase(order.begin());
    }
}

// The same, ORDER.TXT read and written for it.
void touch(const std::string& name, std::int64_t size, std::string label = {})
{
    bool readable = true;
    std::vector<Entry> order = readOrder(&readable);
    if (!readable) {
        // (Written without the others, they would all go as unknown.)
        I_Printf("cache: ORDER.TXT could not be read: %s not listed\n", name.c_str());
        return;
    }
    touchIn(order, name, size, std::move(label));
    writeOrder(order);
}

// Files read, not yet moved to the end of ORDER.TXT (DC_FlushUsed: all
// at once, ORDER.TXT read and written once, not once a file).
std::vector<std::pair<std::string, std::string>> g_used; // (name, label)

// Once a run (DC_Sweep, preparing): what can no longer be read goes.
void sweep(std::vector<Entry>& order)
{
    static bool swept = false;
    PER_GAME(swept);
    if (swept)
        return;
    swept = true;
    auto& files = platform::fileSystem();
    int outdated = 0;
    for (auto it = order.begin(); it != order.end();) {
        const std::string current = currentVersion(kindOf(*it));
        if (!current.empty() && versionOf(it->label) != current) {
            files.remove(rootDir() + it->name);
            it = order.erase(it);
            ++outdated;
        } else {
            ++it;
        }
    }
    if (outdated)
        I_Printf("cache: %d files of an older build removed\n", outdated);
    int unknown = 0;
    std::int64_t kept = 0;
    for (const std::string& folder : files.list(rootDir())) {
        if (folder.back() != '/')
            continue;
        for (const std::string& f : files.list(rootDir() + folder)) {
            const std::string entry = folder + f;
            const bool known = std::any_of(order.begin(), order.end(),
                                           [&entry](const Entry& e) { return e.name == entry; });
            if (!known && f.back() != '/') {
                files.remove(rootDir() + entry);
                ++unknown;
            }
        }
    }
    if (unknown)
        I_Printf("cache: %d files ORDER.TXT does not list removed\n", unknown);
    for (const Entry& e : order)
        kept += e.size;
    I_Printf("cache: %d files, %.1f MB\n", static_cast<int>(order.size()),
             static_cast<double>(kept) / (1024.0 * 1024.0));
}

constexpr std::uint64_t kFnvBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

} // namespace

bool DC_RegisterKind(const char* kind, std::uint64_t version)
{
    kinds().push_back({std::string(kind, 3), hex(version, 16)});
    return true;
}

std::string DC_Label(const char* kind, const std::string& what)
{
    return what + "@" + currentVersion(std::string(kind, 3)) + "." +
           hex(DC_GameKey() & 0xffffffffU, 8);
}

void DC_Sweep(const std::vector<std::string>& games)
{
    bool readable = true;
    std::vector<Entry> order = readOrder(&readable);
    if (!readable) {
        I_Printf("cache: ORDER.TXT could not be read: nothing removed\n");
        return;
    }
    std::vector<std::string> folders;
    folders.reserve(games.size());
    for (const std::string& game : games)
        folders.push_back(DC_GameFolder(game) + "/");
    auto listed = [&folders](const std::string& folder) {
        return std::find(folders.begin(), folders.end(), folder) != folders.end();
    };
    // Theirs out of the order, their folders (and whatever is in them) gone.
    const std::size_t before = order.size();
    order.erase(std::remove_if(order.begin(), order.end(),
                               [&listed](const Entry& e) { return !listed(folderOf(e)); }),
                order.end());
    auto& files = platform::fileSystem();
    int removed = 0;
    for (const std::string& folder : files.list(rootDir())) {
        if (folder.back() != '/' || listed(folder))
            continue;
        const std::string dir = rootDir() + folder;
        for (const std::string& f : files.list(dir))
            if (f.back() != '/' && files.remove(dir + f))
                ++removed;
        files.remove(dir);
    }
    if (removed)
        I_Printf("cache: %d files of games not listed removed\n", removed);
    sweep(order);
    if (order.size() != before)
        writeOrder(order);
}

void DC_Sweep()
{
    bool readable = true;
    std::vector<Entry> order = readOrder(&readable);
    if (!readable) {
        I_Printf("cache: ORDER.TXT could not be read: nothing removed\n");
        return; // (swept the next run)
    }
    const std::size_t before = order.size();
    sweep(order);
    if (order.size() != before)
        writeOrder(order);
}

std::uint64_t DC_Mix(std::uint64_t key, const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < size; ++i)
        key = (key ^ bytes[i]) * kFnvPrime;
    return key;
}

std::uint64_t DC_Mix(std::uint64_t key, std::uint64_t value)
{
    return DC_Mix(key, &value, sizeof value);
}

std::uint64_t DC_GameKey()
{
    // (Made once a run: the files do not change while the game runs.)
    static std::uint64_t key = 0;
    static int lumps = -1;
    PER_GAME(key, lumps);
    if (lumps == W_NumLumps())
        return key;
    std::uint64_t h = kFnvBasis;
    for (int i = 0; i < W_NumSources(); ++i) {
        const std::string& path = W_SourcePath(i);
        h = DC_Mix(h, path.data(), path.size());
        h = DC_Mix(h, static_cast<std::uint64_t>(platform::fileSystem().modifiedTime(path)));
    }
    for (int i = 0; i < W_NumLumps(); ++i) {
        const lumpinfo_t& lump = lumpinfo[i];
        h = DC_Mix(h, lump.name, sizeof lump.name);
        h = DC_Mix(h, (static_cast<std::uint64_t>(static_cast<std::uint32_t>(lump.source)) << 32) |
                          static_cast<std::uint32_t>(lump.position));
        h = DC_Mix(h, static_cast<std::uint64_t>(static_cast<std::uint32_t>(lump.size)));
    }
    key = h;
    lumps = W_NumLumps();
    return key;
}

std::string DC_GameFolder(const std::string& game)
{
    std::string folder;
    for (const char c : game)
        if (std::isalnum(static_cast<unsigned char>(c)) && folder.size() < 16)
            folder += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return folder.empty() ? "GAME" : folder;
}

void DC_SetGame(const std::string& game)
{
    g_game = DC_GameFolder(game);
}

std::int64_t DC_GameBytes(const std::string& game)
{
    const std::string saved = g_game;
    DC_SetGame(game);
    const std::string prefix = g_game + "/";
    g_game = saved;
    std::int64_t bytes = 0;
    for (const Entry& e : readOrder())
        if (e.name.rfind(prefix, 0) == 0)
            bytes += e.size;
    return bytes;
}

int DC_CountKept(const std::string& game, const char* kind)
{
    const std::string saved = g_game;
    DC_SetGame(game);
    const std::string folder = g_game + "/";
    g_game = saved;
    const std::string k(kind, 3);
    const std::string current = currentVersion(k);
    std::vector<std::string> whats;
    for (const Entry& e : readOrder())
        if (folderOf(e) == folder && kindOf(e) == k && !e.label.empty() &&
            versionOf(e.label) == current)
            whats.push_back(whatOf(e.label));
    std::sort(whats.begin(), whats.end());
    return static_cast<int>(std::unique(whats.begin(), whats.end()) - whats.begin());
}

bool DC_IsKept(const char* kind, const std::string& what)
{
    const std::string label = DC_Label(kind, what);
    const std::string folder = g_game + "/";
    const std::string k(kind, 3);
    const std::vector<Entry> order = readOrder();
    return std::any_of(order.begin(), order.end(), [&](const Entry& e) {
        return folderOf(e) == folder && kindOf(e) == k && e.label == label;
    });
}

std::vector<std::string> DC_CheckGame()
{
    bool readable = true;
    std::vector<Entry> order = readOrder(&readable);
    std::vector<std::string> damaged;
    if (!readable)
        return damaged;
    auto& files = platform::fileSystem();
    const std::string folder = g_game + "/";
    const std::size_t before = order.size();
    for (auto it = order.begin(); it != order.end();) {
        if (folderOf(*it) != folder) {
            ++it;
            continue;
        }
        auto file = files.open(rootDir() + it->name, platform::File::Mode::Read);
        Header header;
        const bool whole = file && file->size() == it->size &&
                           file->readExact(&header, sizeof header) && header.magic == kMagic &&
                           kindOf(*it) == std::string(header.kind, 3) &&
                           sizeof header + std::int64_t{header.size} == it->size;
        file.reset();
        if (whole) {
            ++it;
            continue;
        }
        I_Printf("cache: %s (%s) missing or damaged: removed\n", it->name.c_str(),
                 whatOf(it->label).c_str());
        files.remove(rootDir() + it->name);
        if (!it->label.empty())
            damaged.push_back(whatOf(it->label));
        it = order.erase(it);
    }
    if (order.size() != before)
        writeOrder(order);
    return damaged;
}

int DC_DropStale()
{
    bool readable = true;
    std::vector<Entry> order = readOrder(&readable);
    if (!readable)
        return 0;
    auto& files = platform::fileSystem();
    const std::string folder = g_game + "/";
    const std::string game = hex(DC_GameKey() & 0xffffffffU, 8);
    const std::size_t before = order.size();
    order.erase(std::remove_if(order.begin(), order.end(),
                               [&](const Entry& e) {
                                   if (folderOf(e) != folder || gameOf(e.label) == game)
                                       return false;
                                   files.remove(rootDir() + e.name);
                                   return true;
                               }),
                order.end());
    const int dropped = static_cast<int>(before - order.size());
    if (dropped)
        writeOrder(order);
    return dropped;
}

void CacheChecksum::add(const void* data, std::size_t size)
{
    // Adler-32: two sums a byte, taken modulo 65521 only every 5552 bytes
    // (the most before the second could overflow): a few cycles a byte on
    // the PSP, every file read checked for no Memory Stick read more.
    constexpr std::uint32_t kBase = 65521;
    constexpr std::size_t kRun = 5552;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    while (size) {
        const std::size_t run = std::min(size, kRun);
        for (std::size_t i = 0; i < run; ++i) {
            a_ += bytes[i];
            b_ += a_;
        }
        a_ %= kBase;
        b_ %= kBase;
        bytes += run;
        size -= run;
    }
}

bool CacheReader::open(std::uint64_t key, const char* kind, std::string label)
{
    close(false);
    name_ = fileName(key, kind);
    label_ = std::move(label);
    file_ = platform::fileSystem().open(cacheDir() + name_, platform::File::Mode::Read);
    Header header;
    const bool read = file_ && file_->readExact(&header, sizeof header);
    const std::size_t whole = sizeof header + std::size_t{header.size};
    if (!read || header.magic != kMagic || header.key != key ||
        std::strncmp(header.kind, kind, 3) != 0 ||
        file_->size() != static_cast<std::int64_t>(whole)) {
        file_.reset();
        ++g_stats.misses;
        // (Not kept: worked out now, the slow first time; the wheel says so.)
        I_BusyPreparing();
        return false;
    }
    left_ = header.size;
    sum_ = {};
    expected_ = header.sum;
    return true;
}

bool CacheReader::read(void* data, std::size_t size)
{
    if (!file_ || size > left_ || !file_->readExact(data, size))
        return false;
    left_ -= size;
    g_stats.bytesRead += size;
    sum_.add(data, size);
    if (left_ == 0 && sum_.value() != expected_) {
        // Damaged where its header could not tell (the Memory Stick's
        // bytes gone bad): the last read fails, what was read is thrown
        // away and made again, kept under the same name (replacing it).
        I_Printf("cache: %s/%s (%s) damaged (its checksum): made again\n", g_game.c_str(),
                 name_.c_str(), whatOf(label_).c_str());
        file_.reset();
        ++g_stats.misses;
        return false;
    }
    return true;
}

void CacheReader::close(bool used)
{
    if (!file_)
        return;
    file_.reset();
    if (used && left_ == 0) {
        ++g_stats.hits;
        const std::string name = g_game + "/" + name_;
        if (std::none_of(g_used.begin(), g_used.end(),
                         [&name](const auto& used) { return used.first == name; }))
            g_used.emplace_back(name, label_);
    } else {
        ++g_stats.misses;
    }
}

// (Not closed: not marked used, nothing more.)
CacheReader::~CacheReader() = default;

bool CacheWriter::open(std::uint64_t key, const char* kind, std::string label, bool background)
{
    close();
    label_ = std::move(label);
    background_ = background;
    pieces_.clear();
    auto& files = platform::fileSystem();
    files.makeDirectory(cacheDir()); // (CACHE/ itself: the installation's)
    name_ = fileName(key, kind);
    key_ = key;
    std::memcpy(kind_, kind, 3);
    file_ = files.open(cacheDir() + name_, platform::File::Mode::Write);
    Header header; // (its size written when it is known, at close)
    ok_ = file_ && file_->write(&header, sizeof header) == sizeof header;
    written_ = 0;
    digest_ = kFnvBasis;
    sum_ = {};
    pending_.clear();
    if (!ok_) {
        file_.reset();
        I_Printf("cache: could not write %s%s\n", cacheDir().c_str(), name_.c_str());
    }
    return ok_;
}

// -cachedigest: each file kept is logged with a digest of what it holds
// (tools/cachetest.sh: what a kind keeps is unchanged, or its version was
// raised).
static bool digestsLogged()
{
    const bool logged = M_CheckParm("-cachedigest") != 0;
    return logged;
}

void CacheWriter::write(const void* data, std::size_t size)
{
    constexpr std::size_t kChunk = 64 * 1024;
    written_ += size;
    sum_.add(data, size);
    if (digestsLogged())
        digest_ = DC_Mix(digest_, data, size);
    if (!ok_)
        return;
    if (pending_.size() + size > kChunk)
        flush();
    if (size >= kChunk) {
        if (background_)
            pieces_.push_back({data, size, {}}); // (borrowed: written later)
        else if (ok_ && file_->write(data, size) != size)
            ok_ = false;
        return;
    }
    const auto* bytes = static_cast<const unsigned char*>(data);
    pending_.insert(pending_.end(), bytes, bytes + size);
}

void CacheWriter::flush()
{
    if (background_) {
        if (!pending_.empty()) {
            Piece piece;
            piece.own = std::move(pending_);
            piece.size = piece.own.size();
            pieces_.push_back(std::move(piece));
        }
        pending_.clear();
        return;
    }
    if (ok_ && !pending_.empty() &&
        file_->write(pending_.data(), pending_.size()) != pending_.size())
        ok_ = false;
    pending_.clear();
}

bool CacheWriter::close()
{
    if (!file_)
        return false;
    auto& files = platform::fileSystem();
    Header header;
    header.size = static_cast<std::uint32_t>(written_);
    header.key = key_;
    header.sum = sum_.value();
    std::memcpy(header.kind, kind_, 3);
    flush();
    if (background_ && ok_) {
        handOver(&header, sizeof header);
        ++g_stats.writes;
        const std::size_t bytes = sizeof header + written_;
        touch(g_game + "/" + name_, static_cast<std::int64_t>(bytes), label_);
        return true;
    }
    if (ok_)
        ok_ = file_->seek(0) && file_->write(&header, sizeof header) == sizeof header;
    file_.reset();
    if (!ok_) {
        files.remove(cacheDir() + name_); // (a full Memory Stick: not left half written)
        I_Printf("cache: could not keep %s\n", name_.c_str());
        return false;
    }
    ++g_stats.writes;
    if (digestsLogged())
        I_Printf("cache: kept %.3s %s/%s digest %016llx\n", kind_, g_game.c_str(),
                 whatOf(label_).c_str(), static_cast<unsigned long long>(digest_));
    const std::size_t bytes = sizeof header + written_;
    touch(g_game + "/" + name_, static_cast<std::int64_t>(bytes), label_);
    return true;
}

// (Not closed: the file's header still says it holds nothing, so it is
// never read; the next run's sweep removes it.)
CacheWriter::~CacheWriter() = default;

namespace {

// The write handed over: its file and pieces, and how it went.
struct BackgroundWrite
{
    std::unique_ptr<platform::File> file;
    std::vector<CacheWriter::Piece> pieces;
    std::vector<unsigned char> header;
    std::string path;
    std::string name;
    bool ok = false;
    std::uint64_t micros = 0;
};
std::shared_ptr<BackgroundWrite> g_background;

} // namespace

void CacheWriter::handOver(const void* header, std::size_t size)
{
    DC_FinishWrites(); // (one at a time)
    auto job = std::make_shared<BackgroundWrite>();
    job->file = std::move(file_);
    job->pieces = std::move(pieces_);
    const auto* bytes = static_cast<const unsigned char*>(header);
    job->header.assign(bytes, bytes + size);
    job->path = cacheDir() + name_;
    job->name = g_game + "/" + name_;
    pieces_.clear();
    g_background = job;
    // (On its own thread: only the job's own file and pieces, the borrowed
    // ones left alone by the game until DC_FinishWrites.)
    platform::system().startBackground([job]() {
        auto& clock = platform::system();
        const std::uint64_t began = clock.microseconds();
        bool ok = true;
        for (const CacheWriter::Piece& piece : job->pieces) {
            const void* data = piece.own.empty() ? piece.data : piece.own.data();
            if (ok && job->file->write(data, piece.size) != piece.size)
                ok = false;
        }
        if (ok)
            ok = job->file->seek(0) &&
                 job->file->write(job->header.data(), job->header.size()) == job->header.size();
        job->file.reset();
        job->ok = ok;
        job->micros = clock.microseconds() - began;
    });
}

void DC_FlushUsed()
{
    if (g_used.empty())
        return;
    bool readable = true;
    std::vector<Entry> order = readOrder(&readable);
    if (readable) {
        for (auto& [name, label] : g_used)
            touchIn(order, name, -1, std::move(label));
        writeOrder(order);
    } else {
        I_Printf("cache: ORDER.TXT could not be read: %d files read not marked used\n",
                 static_cast<int>(g_used.size()));
    }
    g_used.clear();
}

void DC_FinishWrites()
{
    if (!g_background)
        return;
    platform::system().finishBackground();
    const std::shared_ptr<BackgroundWrite> job = std::move(g_background);
    g_background.reset();
    if (!job->ok) {
        platform::fileSystem().remove(job->path); // (not left half written)
        I_Printf("cache: could not keep %s\n", job->name.c_str());
        return;
    }
    I_Printf("cache: %s written in the background in %d ms\n", job->name.c_str(),
             static_cast<int>(job->micros / 1000));
}

std::int64_t DC_TotalBytes()
{
    std::int64_t bytes = 0;
    for (const Entry& e : readOrder())
        bytes += e.size;
    return bytes;
}

namespace {

std::string prepareFile()
{
    return rootDir() + "PREPARE.TXT";
}

std::vector<std::string> readPrepare()
{
    std::vector<std::string> keys;
    auto file = platform::fileSystem().open(prepareFile(), platform::File::Mode::Read);
    if (!file)
        return keys;
    std::string text(static_cast<std::size_t>(std::max<std::int64_t>(file->size(), 0)), '\0');
    if (!file->readExact(text.data(), text.size()))
        return keys;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        if (end > at)
            keys.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return keys;
}

void writePrepare(const std::vector<std::string>& keys)
{
    auto& files = platform::fileSystem();
    if (keys.empty()) {
        files.remove(prepareFile());
        return;
    }
    // A line a key. (They once ran together on one line, read back as a
    // single game no entry matched: with more than one game queued,
    // nothing was prepared.)
    std::string text;
    for (const std::string& key : keys)
        text.append(key).push_back('\n');
    auto file = files.open(prepareFile(), platform::File::Mode::Write);
    if (file)
        file->write(text.data(), text.size());
}

} // namespace

void DC_QueuePrepare(const std::vector<std::string>& keys)
{
    writePrepare(keys);
}

std::string DC_NextPrepare()
{
    std::vector<std::string> keys = readPrepare();
    if (keys.empty())
        return {};
    std::string next = keys.front();
    keys.erase(keys.begin());
    writePrepare(keys);
    return next;
}

int DC_PrepareLeft()
{
    return static_cast<int>(readPrepare().size());
}

void DC_CancelPrepare()
{
    writePrepare({});
}

const CacheStats& DC_Stats()
{
    return g_stats;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_background, g_used, g_stats);
PER_GAME_REMADE([] { std::string("GAME").swap(g_game); });

} // namespace engine
