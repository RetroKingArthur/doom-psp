// SPDX-License-Identifier: GPL-2.0-or-later
//
// What is worked out from the game's data, kept on the Memory Stick
// between runs so that starting the game or a level does not work it out
// again: PSPDOOM/CACHE/<game>/<key>.<kind>, a file each (the start's tables of
// textures and sprites, a level's hardware geometry...). Up to the
// launcher's CACHE: LIMIT in all (cache_limit_mb), the files used longest
// ago let go first (CACHE/ORDER.TXT: the files, the most recently used
// last, and their sizes).
//
// A file is found by its key, which its maker builds from everything it
// was worked out from (DC_GameKey: the game's files, each's size and time
// changed, and their lumps; and the version of the code that made it), and
// holds the whole key, its size and a checksum of its data (read, it is
// checked: bytes gone bad on the Memory Stick): anything else read there
// is ignored and made again.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace platform {
class File;
}

namespace engine {

// The game's folder: CACHE/<game>/ (its save folder's name, D_IdentifyGame:
// its letters and digits, up to 16; once 8, and FREEDOOM1, Phase 1's, and
// Phase 2's title shared FREEDOOM, each replacing the other's tables).
// (Never cleared from the launcher: the LIMIT lets the oldest go, and what
// a game's changed files made is dropped as its cache is made again.)
void DC_SetGame(const std::string& game);
std::string DC_GameFolder(const std::string& game); // (DC_SetGame's)
std::string DC_Game();                              // the game set's folder name (DC_SetGame)
// How much of the cache a game's folder holds (bytes; ORDER.TXT's count).
std::int64_t DC_GameBytes(const std::string& game);

// What a kept file is of, which build made it and from which data: its
// label in ORDER.TXT, "<what>@<version>.<game>" (DC_Label). Each kind of
// file (its three letters) is registered with the version of the code that
// makes it (raised when what it keeps changes); a file of another version
// (an older build's) can never be read, and is deleted (DC_Sweep). A file kept for
// the same `what` and kind replaces the one before (a level made again for
// changed data).
bool DC_RegisterKind(const char* kind, std::uint64_t version);   // (for static initializers)
std::string DC_Label(const char* kind, const std::string& what); // the game loaded's
// Preparing's (only: the launcher's start and playing check nothing), once
// a run: files of an older build's version, files from before labels (none
// of a registered kind has none now) and files ORDER.TXT does not know are
// deleted. CACHE sweeps as it starts; CACHE ALL GAMES first with
// every game the launcher lists, the folders of others (a game no longer
// on the Memory Stick, a folder renamed) going too.
void DC_Sweep();
void DC_Sweep(const std::vector<std::string>& games);
// How many different `what`s of `kind` a game's folder holds at this
// build's version (GAME DETAILS: levels with their geometry kept).
int DC_CountKept(const std::string& game, const char* kind);
// Whether the game loaded has `what` of `kind` kept, at this build's
// version and from the same data (CACHE skips such a level
// without loading it).
bool DC_IsKept(const char* kind, const std::string& what);
// CACHE's check of the game loaded's files, quick (each opened, its
// header read): there, of the size ORDER.TXT says, its header whole (its
// kind, its size). Each failing it is deleted and out of the order; the
// `what`s they were of are returned (their levels made again).
std::vector<std::string> DC_CheckGame();
// After a whole CACHE: the game loaded's files made from other data
// (its files since changed) and not kept again by it, deleted (a level no
// longer in the game, or one not prepared). How many.
int DC_DropStale();
// The whole cache's size.
std::int64_t DC_TotalBytes();

// The launcher's CACHE ALL GAMES: the games (catalog keys) still to be
// prepared, one a run (-precache), CACHE/PREPARE.TXT. Next takes the first
// off ("" none left); Cancel forgets them all.
void DC_QueuePrepare(const std::vector<std::string>& keys);
std::string DC_NextPrepare();
int DC_PrepareLeft();
void DC_CancelPrepare();

// The game loaded (after W_Init): its files (path, size, time changed) and
// every lump's name, file, place and size. The same key: the same data.
std::uint64_t DC_GameKey();

// A digest of more key material (folded into a key).
std::uint64_t DC_Mix(std::uint64_t key, const void* data, std::size_t size);
std::uint64_t DC_Mix(std::uint64_t key, std::uint64_t value);

// A checksum of a kept file's data (Adler-32), in its header: read, the
// file is checked as a whole whatever pieces it is read in.
class CacheChecksum
{
public:
    void add(const void* data, std::size_t size);
    std::uint32_t value() const { return (b_ << 16) | a_; }

private:
    std::uint32_t a_ = 1;
    std::uint32_t b_ = 0;
};

// A kept file read a piece at a time, straight into where it goes (no copy
// of it all in memory: the PSP-1000 has little to spare). `kind`: three
// letters (the file's extension). open: false when it is not kept (or was
// made for another key, or damaged). The read that ends it fails when its
// data does not match its checksum (what was read thrown away: made again).
// close(used): it is marked used only if everything was read and found
// right.
class CacheReader
{
public:
    // `label`: DC_Label, recorded when the file is used (its data's
    // part brought up to date: the same level from re-copied WADs).
    bool open(std::uint64_t key, const char* kind, std::string label = {});
    bool read(void* data, std::size_t size);
    std::size_t left() const { return left_; }
    void close(bool used);
    ~CacheReader();

private:
    std::unique_ptr<platform::File> file_;
    std::size_t left_ = 0;
    CacheChecksum sum_;
    std::uint32_t expected_ = 0;
    std::string name_;
    std::string label_;
};

// A file kept a piece at a time; close() finishes it (a write that failed:
// nothing is kept; false, and said in the log). Pieces are gathered and
// written 64 KiB at a time: each Memory Stick write costs milliseconds
// (the texture table, about 10,000 small pieces, took 26 s written one by
// one). `label`: DC_Label (what the file is of), kept beside it in ORDER.TXT.
//
// `background`: close() hands the writing over (System::startBackground)
// and returns, the game going on meanwhile. Pieces of 64 KiB and more are
// then not copied but written from where they are: they must stay there,
// unchanged, until DC_FinishWrites. (A write that fails there: said then,
// the file removed; one cut short leaves its header saying it holds
// nothing, never read.)
class CacheWriter
{
public:
    bool open(std::uint64_t key, const char* kind, std::string label = {}, bool background = false);
    void write(const void* data, std::size_t size);
    bool close();
    ~CacheWriter();

    // Background: a piece to write (borrowed, or its own copy).
    struct Piece
    {
        const void* data = nullptr;
        std::size_t size = 0;
        std::vector<unsigned char> own;
    };

private:
    void flush();
    // (Background: the header's bytes, written last, at the start.)
    void handOver(const void* header, std::size_t size);

    std::unique_ptr<platform::File> file_;
    bool background_ = false;
    std::vector<Piece> pieces_; // background: what close hands over
    std::vector<unsigned char> pending_;
    std::size_t written_ = 0;
    bool ok_ = false;
    std::uint64_t key_ = 0;
    std::uint64_t digest_ = 0; // of the bytes kept (-cachedigest: logged)
    CacheChecksum sum_;        // (in the header)
    std::string name_;
    std::string label_;
    char kind_[4] = {};
};

// The files read since the last time moved to the end of ORDER.TXT (the
// most recently used, the last to go past the LIMIT), together: as a level
// or the game's start is loaded, not once a file read.
void DC_FlushUsed();

// The background write CacheWriter handed over (if any), finished: waited
// for, a failure said and its file removed. Before what it borrows goes.
void DC_FinishWrites();

// What a run read and wrote (the log's "cache" line at a level start).
struct CacheStats
{
    int hits = 0;
    int misses = 0;
    int writes = 0;
    std::uint64_t bytesRead = 0;
};
const CacheStats& DC_Stats();

} // namespace engine
