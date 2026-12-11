// SPDX-License-Identifier: GPL-2.0-or-later
//
// DEHACKED: see d_deh.h.
//
// The patch reader: its sections, those of DeHackEd 3.0 (patch format 6, as
// Chocolate Doom reads it) and of Boom's BEX, with DSDHacked's. What can be
// changed, by whose standard, is in tables (game/deh); what is in none is
// reported and left out.
//
#include "game/d_deh.h"

#include "core/deh_misc.h"
#include "core/deh_tables.h"
#include "core/info.h"
#include "core/per_game.h"
#include "core/sounds.h"
#include "core/z_zone.h"
#include "game/deh/deh_dsdhacked.h"
#include "game/deh/deh_fields.h"
#include "game/deh/deh_text.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <strings.h>
#include <vector>

namespace engine {

namespace deh_internal {
DehMisc g_misc;
} // namespace deh_internal

namespace {

using namespace deh;

std::vector<std::string> g_warnings;
bool g_declaresMbf21 = false;

// ---------------------------------------------------------------------------
// Text helpers
// ---------------------------------------------------------------------------

std::string trim(const std::string& s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])))
        ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool startsWith(const std::string& s, const char* prefix)
{
    const std::size_t n = std::strlen(prefix);
    return s.size() >= n && strncasecmp(s.c_str(), prefix, n) == 0;
}

// The whole numbers in `text` after `skip` leading words: "par 1 2 30"
// with skip 1 gives 1, 2, 30. Stops at the first word that is not one.
std::vector<long> numbers(const std::string& text, int skip)
{
    std::vector<long> out;
    std::size_t i = 0;
    int word = 0;
    while (i < text.size()) {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])))
            ++i;
        const std::size_t start = i;
        while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i])))
            ++i;
        if (start == i)
            break;
        if (word++ < skip)
            continue;
        char* end = nullptr;
        const std::string token = text.substr(start, i - start);
        const long v = std::strtol(token.c_str(), &end, 10);
        if (!end || *end != '\0')
            break;
        out.push_back(v);
    }
    return out;
}

// A whole number, decimal (or 0x hexadecimal); false if it is not one.
bool parseInt(const std::string& text, long& value)
{
    const std::string t = trim(text);
    if (t.empty())
        return false;
    char* end = nullptr;
    value = std::strtol(t.c_str(), &end, 0);
    return end && *end == '\0';
}

// ---------------------------------------------------------------------------
// The patch reader
// ---------------------------------------------------------------------------

class Patch final : private Warnings
{
public:
    Patch(const char* text, std::size_t length, const char* source)
        : text_(text, length), source_(source)
    {
        text_.erase(std::remove(text_.begin(), text_.end(), '\r'), text_.end());
        originalAction(0); // (kept before this patch changes anything)
        originalNames();
    }

    void apply()
    {
        std::string line;
        while (nextLine(line)) {
            const std::string t = trim(line);
            if (t.empty() || t[0] == '#')
                continue;
            section(t);
        }
    }

private:
    bool nextLine(std::string& line)
    {
        if (pos_ >= text_.size())
            return false;
        const std::size_t end = text_.find('\n', pos_);
        line = text_.substr(pos_, end == std::string::npos ? std::string::npos : end - pos_);
        pos_ = end == std::string::npos ? text_.size() : end + 1;
        ++lineNumber_;
        return true;
    }

    void warn(const std::string& what) override
    {
        char where[64];
        std::snprintf(where, sizeof(where), " (%s, line %d)", source_.c_str(), lineNumber_);
        g_warnings.push_back(what + where);
    }

    // A section's "Field = value" lines, up to a blank line. Calls
    // `field(name, value)`; a line that is not one ends the section (it is
    // read again as the next header).
    void fields(const std::function<void(const std::string&, const std::string&)>& field)
    {
        for (;;) {
            const std::size_t mark = pos_;
            const int markLine = lineNumber_;
            std::string line;
            if (!nextLine(line))
                return;
            const std::string t = trim(line);
            if (t.empty())
                return;
            if (t[0] == '#')
                continue;
            const std::size_t eq = t.find('=');
            if (eq == std::string::npos) {
                pos_ = mark; // a header without the blank line before it
                lineNumber_ = markLine;
                return;
            }
            field(lower(trim(t.substr(0, eq))), trim(t.substr(eq + 1)));
        }
    }

    void section(const std::string& header)
    {
        long n = 0;
        const std::string h = lower(header);
        if (startsWith(h, "doom version")) {
            // 2021: MBF21 (and DSDHacked's numbering).
            const std::size_t eq = h.find('=');
            long version = 0;
            if (eq != std::string::npos && parseInt(trim(h.substr(eq + 1)), version) &&
                version == 2021)
                g_declaresMbf21 = true;
            return;
        }
        if (startsWith(h, "patch file") || startsWith(h, "patch format"))
            return;
        if (h == "[strings]")
            return strings();
        if (h == "[pars]")
            return pars();
        if (h == "[codeptr]")
            return codePointers();
        if (h == "[sprites]")
            return nameTable(true);
        if (h == "[sounds]")
            return nameTable(false);
        if (h == "[music]")
            return musicNames();
        if (h == "[helper]") // MBF's helper dogs: none here
            return skipBexSection();
        if (h[0] == '[') {
            warn("section " + header + " is not supported");
            return skipBexSection();
        }
        const std::size_t space = h.find(' ');
        const std::string kind = h.substr(0, space);
        const std::string rest = space == std::string::npos ? "" : h.substr(space + 1);
        if (kind == "text")
            return textBlock(rest);
        if (kind == "include") {
            warn("INCLUDE is not supported");
            return;
        }
        // Thing 12 (Imp), Frame 34, Pointer 5 (Frame 34), Weapon 2, ...
        const std::string number = rest.substr(0, rest.find(' '));
        if (!parseInt(number, n)) {
            warn("unknown line: " + header);
            return;
        }
        if (kind == "thing")
            return thing(n);
        if (kind == "frame")
            return frame(n);
        if (kind == "pointer")
            return pointer(rest);
        if (kind == "weapon")
            return weapon(n);
        if (kind == "ammo")
            return ammo(n);
        if (kind == "misc")
            return misc();
        if (kind == "sound" || kind == "sprite") // fields the engine has no use for
            return skipFields();
        if (kind == "cheat") {
            warn("cheat changes are not supported");
            return skipFields();
        }
        warn("unknown section: " + header);
        skipFields();
    }

    // A field's value as its setter takes it; false (said) if it cannot be.
    bool read(Takes takes, List<NamedFlag> flags, List<NamedFlag> moreFlags,
              const std::string& value, long& v)
    {
        if (takes == Takes::Flags) {
            v = flagsOf(value, flags, moreFlags);
            return true;
        }
        if (!parseInt(value, v)) {
            warn("not a number: " + value);
            return false;
        }
        if (takes == Takes::Number)
            return true;
        if (v < 0 || v >= kMaxIndex) {
            warn((takes == Takes::Frame   ? "no frame "
                  : takes == Takes::Thing ? "no thing "
                                          : "no sprite ") +
                 value);
            return false;
        }
        if (takes == Takes::Frame)
            v = frameIndex(v);
        else if (takes == Takes::Thing)
            v = v == 0 ? -1 : thingNumber(v) - 1;
        else if (v >= numsprnames)
            DEH_GrowSprites(static_cast<int>(v + 1));
        return true;
    }

    // In none of the standards' tables.
    void unknownField(const char* kind, const std::string& name, const std::string& value)
    {
        long v = 0;
        if (!parseInt(value, v))
            return warn("not a number: " + value);
        warn(std::string(kind) + " field '" + name + "' is not supported");
    }

    // A section of `kind` (for the warnings): its fields looked up in the
    // standards' tables (`table`: which of a standard's), each value given
    // to its setter on what `edited()` gives (looked up once the value is
    // known: a number may grow the tables).
    template <typename T, typename Edited>
    void fieldsOf(const char* kind, List<Field<T>> Standard::* table, Edited edited)
    {
        fields([&](const std::string& name, const std::string& value) {
            const Field<T>* field = nullptr;
            for (const Standard* standard : kStandards)
                for (const Field<T>& f : standard->*table)
                    if (!field && name == f.name)
                        field = &f;
            if (!field)
                return unknownField(kind, name, value);
            long v = 0;
            const bool text = field->takes == Takes::Text;
            if (!text && !read(field->takes, field->flags, field->moreFlags, value, v))
                return;
            if (text && field->setText) {
                decltype(auto) what = edited();
                field->setText(what, value, *this);
            } else if (field->set) {
                decltype(auto) what = edited();
                field->set(what, v);
            }
        });
    }

    void skipFields()
    {
        fields([](const std::string&, const std::string&) {});
    }

    void thing(long number)
    {
        if (number < 1 || number > kMaxIndex) {
            warn("no thing " + std::to_string(number));
            return skipFields();
        }
        const int place = thingNumber(number) - 1; // (DSDHacked: its place)
        fieldsOf("thing", &Standard::things,
                 [place]() -> mobjinfo_t& { return DEH_EditMobjInfo()[place]; });
    }

    // A number, or names from the tables joined by + | , or spaces.
    long flagsOf(const std::string& value, List<NamedFlag> table, List<NamedFlag> more)
    {
        long v = 0;
        if (parseInt(value, v))
            return v;
        unsigned bits = 0;
        std::string word;
        auto flush = [&] {
            if (word.empty())
                return;
            bool known = false;
            for (const List<NamedFlag>& names : {table, more})
                for (const NamedFlag& f : names)
                    if (!known && strcasecmp(f.name, word.c_str()) == 0) {
                        bits |= f.bits;
                        known = true;
                    }
            if (!known)
                warn("flag " + word + " is not supported");
            word.clear();
        };
        for (char c : value) {
            if (c == '+' || c == '|' || c == ',' || std::isspace(static_cast<unsigned char>(c)))
                flush();
            else
                word.push_back(c);
        }
        flush();
        return static_cast<int>(bits);
    }

    void frame(long number)
    {
        if (number < 0 || number >= kMaxIndex) {
            warn("no frame " + std::to_string(number));
            return skipFields();
        }
        const long place = frameIndex(number); // (DSDHacked: its place)
        fieldsOf("frame", &Standard::frames,
                 [place] { return FrameEdit{DEH_EditStates()[place], place}; });
    }

    // Pointer 5 (Frame 34): frame 34's action becomes the original action
    // of the frame given as "Codep Frame".
    void pointer(const std::string& rest)
    {
        long target = -1;
        const std::size_t f = rest.find("frame");
        if (f != std::string::npos) {
            std::string digits;
            for (std::size_t i = f + 5; i < rest.size(); ++i) {
                if (std::isdigit(static_cast<unsigned char>(rest[i])))
                    digits.push_back(rest[i]);
                else if (!digits.empty())
                    break;
            }
            parseInt(digits, target);
        }
        fields([&](const std::string& name, const std::string& value) {
            long v = 0;
            if (name != "codep frame" || !parseInt(value, v))
                return;
            if (target < 0 || target >= kMaxIndex || v < 0 || v >= kMaxIndex) {
                warn("bad code pointer: frame " + std::to_string(target) + " = " + value);
                return;
            }
            const int place = frameIndex(target);
            DEH_EditStates()[place].action = originalAction(v);
        });
    }

    void weapon(long number)
    {
        if (number < 0 || number >= NUMWEAPONS) {
            warn("no weapon " + std::to_string(number));
            return skipFields();
        }
        fieldsOf("weapon", &Standard::weapons,
                 [number]() -> weaponinfo_t& { return DEH_EditWeaponInfo()[number]; });
    }

    void ammo(long number)
    {
        if (number < 0 || number >= NUMAMMO) {
            warn("no ammo " + std::to_string(number));
            return skipFields();
        }
        fields([&](const std::string& name, const std::string& value) {
            long v = 0;
            if (!parseInt(value, v))
                return warn("not a number: " + value);
            if (name == "max ammo")
                DEH_EditMaxAmmo()[number] = static_cast<int>(v);
            else if (name == "per ammo")
                DEH_EditClipAmmo()[number] = static_cast<int>(v);
            else
                warn("ammo field '" + name + "' is not supported");
        });
    }

    void misc()
    {
        fieldsOf("misc", &Standard::misc, []() -> DehMisc& { return deh_internal::g_misc; });
    }

    // Text <old length> <new length>, then that many characters of each,
    // newlines included.
    void textBlock(const std::string& rest)
    {
        const std::vector<long> lengths = numbers(rest, 0);
        const long oldLength = lengths.size() >= 2 ? lengths[0] : -1;
        const long newLength = lengths.size() >= 2 ? lengths[1] : -1;
        if (oldLength < 0 || newLength < 0 ||
            pos_ + static_cast<std::size_t>(oldLength + newLength) > text_.size()) {
            warn("bad Text block");
            return;
        }
        const std::string from = text_.substr(pos_, static_cast<std::size_t>(oldLength));
        const std::string to = text_.substr(pos_ + static_cast<std::size_t>(oldLength),
                                            static_cast<std::size_t>(newLength));
        for (std::size_t i = pos_; i < pos_ + static_cast<std::size_t>(oldLength + newLength); ++i)
            lineNumber_ += text_[i] == '\n';
        pos_ += static_cast<std::size_t>(oldLength + newLength);
        replaceText(from, to);
    }

    // [STRINGS]: NAME = text, with \n for newlines; a line ending in a
    // backslash continues on the next.
    void strings()
    {
        bexLines([&](const std::string& line) {
            const std::size_t eq = line.find('=');
            if (eq == std::string::npos)
                return warn("not a string: " + line);
            const std::string name = trim(line.substr(0, eq));
            std::string value = trim(line.substr(eq + 1));
            while (!value.empty() && value.back() == '\\') {
                value.pop_back();
                std::string more;
                if (!nextLine(more))
                    break;
                value += trim(more);
            }
            std::string text;
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '\\' && i + 1 < value.size() && value[i + 1] == 'n') {
                    text.push_back('\n');
                    ++i;
                } else
                    text.push_back(value[i]);
            }
            if (const char* original = originalText(name))
                replaceText(original, text);
            else if (!otherPortsString(name))
                warn("no string named " + name);
        });
    }

    // [PARS]: par <episode> <map> <seconds>, or par <map> <seconds> (Doom II).
    void pars()
    {
        bexLines([&](const std::string& line) {
            const std::vector<long> n =
                startsWith(line, "par ") ? numbers(line, 1) : std::vector<long>{};
            int* par = nullptr;
            long c = 0;
            if (n.size() == 3) {
                par = DEH_EditPar(static_cast<int>(n[0]), static_cast<int>(n[1]));
                c = n[2];
            } else if (n.size() == 2) {
                par = DEH_EditCommercialPar(static_cast<int>(n[0]));
                c = n[1];
            }
            if (par)
                *par = static_cast<int>(c);
            else
                warn("bad par: " + line);
        });
    }

    // [CODEPTR]: FRAME <n> = <action>, the action by its name (A_Look or
    // Look).
    void codePointers()
    {
        bexLines([&](const std::string& line) {
            const std::size_t eq = line.find('=');
            const std::vector<long> n = startsWith(line, "frame ") && eq != std::string::npos
                                            ? numbers(line.substr(0, eq), 1)
                                            : std::vector<long>{};
            const long frameNumber = n.size() == 1 ? n[0] : -1;
            if (frameNumber < 0 || frameNumber >= kMaxIndex)
                return warn("bad code pointer: " + line);
            const int place = frameIndex(frameNumber); // (DSDHacked: its place)
            std::string name = trim(line.substr(eq + 1));
            if (startsWith(name, "A_"))
                name = name.substr(2);
            for (const Standard* standard : kStandards)
                for (const NamedAction& a : standard->actions)
                    if (strcasecmp(a.name, name.c_str()) == 0) {
                        DEH_EditStates()[place].action = a.action;
                        return;
                    }
            warn("code pointer A_" + name + " is not supported");
        });
    }

    // [SPRITES] / [SOUNDS]: OLD = NEW renames an original name; a number
    // on the left (DSDHacked) names that sprite or sound, adding it.
    void nameTable(bool sprites)
    {
        bexLines([&](const std::string& line) {
            const std::size_t eq = line.find('=');
            if (eq == std::string::npos)
                return warn("bad line: " + line);
            const std::string left = trim(line.substr(0, eq));
            std::string right = trim(line.substr(eq + 1));
            long n = 0;
            if (parseInt(left, n)) {
                if (n < 0 || n >= kMaxIndex || (sprites && right.size() != 4))
                    return warn("bad line: " + line);
                if (sprites) {
                    if (n >= numsprnames)
                        DEH_GrowSprites(static_cast<int>(n + 1));
                    for (char& c : right)
                        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    DEH_EditSpriteNames()[n] = keepName(right);
                } else {
                    if (n < 1)
                        return warn("bad line: " + line);
                    if (n >= numsfx)
                        DEH_GrowSounds(static_cast<int>(n + 1));
                    S_sfx[n].name = keepName(lower(right));
                }
                return;
            }
            const OriginalNames& names = originalNames();
            const std::vector<std::string>& list = sprites ? names.sprites : names.sounds;
            for (std::size_t i = 0; i < list.size(); ++i) {
                if (strcasecmp(list[i].c_str(), left.c_str()) != 0)
                    continue;
                if (sprites)
                    DEH_EditSpriteNames()[i] = keepName(right);
                else
                    S_sfx[i + 1].name = keepName(lower(right));
                return;
            }
            warn("no such name: " + line);
        });
    }

    // [MUSIC]: OLD = NEW, music lump names without D_.
    void musicNames()
    {
        bexLines([&](const std::string& line) {
            const std::size_t eq = line.find('=');
            if (eq == std::string::npos)
                return warn("bad line: " + line);
            const std::string left = lower(trim(line.substr(0, eq)));
            const std::string right = lower(trim(line.substr(eq + 1)));
            const std::vector<std::string>& music = originalNames().music;
            for (std::size_t i = 0; i < music.size(); ++i)
                if (music[i] == left) {
                    S_music[i + 1].name = keepName(right);
                    return;
                }
            warn("no such music: " + line);
        });
    }

    // A BEX section's lines, up to the next [section] or the end. Blank
    // lines and comments are skipped.
    void bexLines(const std::function<void(const std::string&)>& handle)
    {
        for (;;) {
            const std::size_t mark = pos_;
            const int markLine = lineNumber_;
            std::string line;
            if (!nextLine(line))
                return;
            const std::string t = trim(line);
            if (t.empty() || t[0] == '#')
                continue;
            if (t[0] == '[' || isVanillaHeader(t)) {
                pos_ = mark;
                lineNumber_ = markLine;
                return;
            }
            handle(t);
        }
    }

    void skipBexSection()
    {
        bexLines([](const std::string&) {});
    }

    static bool isVanillaHeader(const std::string& t)
    {
        for (const char* h : {"thing ", "frame ", "pointer ", "weapon ", "ammo ", "misc ", "sound ",
                              "sprite ", "cheat ", "text "})
            if (startsWith(t, h) && t.find('=') == std::string::npos)
                return true;
        return false;
    }

    std::string text_;
    std::string source_;
    std::size_t pos_ = 0;
    int lineNumber_ = 0;
};

void report(const char* source, std::size_t before)
{
    const std::size_t count = g_warnings.size() - before;
    if (!count)
        return;
    I_Printf("DEHACKED %s: %u lines not applied\n", source, static_cast<unsigned>(count));
    for (std::size_t i = before; i < g_warnings.size() && i < before + 5; ++i)
        I_Printf("  %s\n", g_warnings[i].c_str());
}

} // namespace

namespace {
// FNV-1a over every patch applied, in order (DEH_Fingerprint).
std::uint32_t g_fingerprint = 2166136261u;
} // namespace

void DEH_Apply(const char* text, std::size_t length, const char* source)
{
    for (std::size_t i = 0; i < length; ++i)
        g_fingerprint = (g_fingerprint ^ static_cast<unsigned char>(text[i])) * 16777619u;
    Patch(text, length, source).apply();
    applyArguments();
}

std::uint32_t DEH_Fingerprint()
{
    return g_fingerprint;
}

bool DEH_LoadFile(const std::string& path)
{
    auto file = platform::fileSystem().open(path, platform::File::Mode::Read);
    if (!file)
        return false;
    std::string text(static_cast<std::size_t>(file->size()), '\0');
    if (!file->readExact(text.data(), text.size()))
        return false;
    const std::size_t before = g_warnings.size();
    DEH_Apply(text.data(), text.size(), path.c_str());
    I_Printf("DEHACKED: %s (frames: %d)\n", path.c_str(), numstates);
    report(path.c_str(), before);
    return true;
}

void DEH_LoadLumps(int from, int to)
{
    for (int lump = 0; lump < W_NumLumps(); ++lump) {
        if (strncasecmp(lumpinfo[lump].name, "DEHACKED", 8) != 0 || lumpinfo[lump].source < from ||
            lumpinfo[lump].source >= to)
            continue;
        auto* data = W_CacheLumpNumAs<char>(lump, PU_STATIC);
        const std::size_t before = g_warnings.size();
        char source[64];
        std::snprintf(source, sizeof(source), "lump %d", lump);
        DEH_Apply(data, static_cast<std::size_t>(W_LumpLength(lump)), source);
        I_Printf("DEHACKED: lump %d (frames: %d)\n", lump, numstates);
        report(source, before);
        Z_ChangeTag(data, PU_CACHE);
    }
}

bool DEH_DeclaresMbf21()
{
    return g_declaresMbf21;
}

bool DEH_UsesMbfFlags()
{
    return usesMbfFlags();
}

const std::vector<std::string>& DEH_Warnings()
{
    return g_warnings;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_warnings, g_fingerprint, g_declaresMbf21, deh_internal::g_misc);

} // namespace engine
