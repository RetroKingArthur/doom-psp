// SPDX-License-Identifier: GPL-2.0-or-later
//
// DEHACKED: see d_deh.h.
//
// The patch format of DeHackEd 3.0 (patch format 6), as Chocolate Doom
// reads it, and the extensions of Boom's BEX that vanilla-style mods use:
// [STRINGS], [PARS], [CODEPTR] and thing flags by name. MBF's and later
// additions (new code pointers, thing and frame fields) are reported and
// left out.
//
#include "game/d_deh.h"
#include "core/per_game.h"

#include "core/d_englsh.h"
#include "core/deh_misc.h"
#include "core/deh_tables.h"
#include "core/doomdef.h"
#include "core/dstrings.h"
#include "core/info.h"
#include "core/info_actions.h"
#include "core/sounds.h"
#include "play/p_mobj.h"
#include "platform/Platform.h"
#include "sys/i_system.h"
#include "core/z_zone.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <deque>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <strings.h>
#include <unordered_map>
#include <vector>

namespace engine {

namespace deh_internal {
DehMisc g_misc;
} // namespace deh_internal

namespace {

// Replacement texts, by the original text.
std::unordered_map<std::string, std::string> g_text;

std::vector<std::string> g_warnings;
bool g_declaresMbf21 = false;
bool g_usesMbfFlags = false; // a thing given TOUCHY, BOUNCES or FRIEND

// The state actions before any patch: "Pointer" and "Codep Frame" copy
// another frame's original action.
std::array<actionf_t, NUMSTATES>& originalActions()
{
    static std::array<actionf_t, NUMSTATES> actions = [] {
        std::array<actionf_t, NUMSTATES> a{};
        for (int i = 0; i < NUMSTATES; ++i)
            a[static_cast<std::size_t>(i)] = DEH_EditStates()[i].action;
        return a;
    }();
    return actions;
}

// Frame `n`'s action before any patch (none for a patch's new frames).
actionf_t originalAction(long n)
{
    return n >= 0 && n < NUMSTATES ? originalActions()[static_cast<std::size_t>(n)] : actionf_t();
}

// DSDHacked: a patch may number new frames, things, sprites and sounds
// past the original tables (they grow), up to this.
constexpr long kMaxIndex = 1 << 20;

// A frame's place in the table, from the number a patch gives it. Up to
// kDenseFrames a number is its own place (the original frames, DEHEXTRA's
// 1089-3999). Past it, a number gets the table's next place the first time
// a patch names it: patches number new frames anywhere (Crispy and Brutal's
// from 70001, its add-ons' up to 120292), and filling the table up to them
// would take megabytes of the PSP's memory (72 bytes a frame). Every frame
// a patch names goes through here: its section, Next frame, things' and
// weapons' frames, [CODEPTR], and the frames actions jump to
// (translateFrameArgs).
constexpr long kDenseFrames = 4000;
std::unordered_map<long, int> g_frameIndex;

int frameIndex(long number)
{
    if (number < kDenseFrames) {
        if (number >= numstates)
            DEH_GrowStates(static_cast<int>(number + 1));
        return static_cast<int>(number);
    }
    const auto [it, added] = g_frameIndex.try_emplace(number, numstates);
    if (added)
        DEH_GrowStates(numstates + 1);
    return it->second;
}

// The same for things, by DeHackEd's numbers (1 the player; the table's
// place is one less). Crispy and Brutal's new things are 70001-70127: a
// table up to them would take 11.5 MB (164 bytes a thing), and every map
// thing placed would be looked for through all of it. Every thing a patch
// names goes through here: its section, Dropped item, and the things
// actions spawn (translateFrameArgs).
constexpr long kDenseThings = 1000;
std::unordered_map<long, int> g_thingNumber;

int thingNumber(long number)
{
    if (number <= kDenseThings) {
        if (number > nummobjtypes)
            DEH_GrowMobjInfo(static_cast<int>(number));
        return static_cast<int>(number);
    }
    const auto [it, added] = g_thingNumber.try_emplace(number, nummobjtypes + 1);
    if (added)
        DEH_GrowMobjInfo(nummobjtypes + 1);
    return it->second;
}

// The original sprite, sound and music names (Text blocks match them).
struct OriginalNames
{
    std::vector<std::string> sprites, sounds, music;
};

const OriginalNames& originalNames()
{
    static const OriginalNames names = [] {
        OriginalNames n;
        for (int i = 0; i < NUMSPRITES; ++i)
            n.sprites.emplace_back(DEH_EditSpriteNames()[i]);
        for (int i = 1; i < NUMSFX; ++i)
            n.sounds.emplace_back(S_sfx[i].name ? S_sfx[i].name : "");
        for (int i = 1; i < NUMMUSIC; ++i)
            n.music.emplace_back(S_music[i].name ? S_music[i].name : "");
        return n;
    }();
    return names;
}

// Names that replace sprite, sound and music names must outlive the patch
// text: kept here.
std::vector<std::unique_ptr<char[]>> g_names;

const char* keepName(const std::string& s)
{
    auto copy = std::make_unique<char[]>(s.size() + 1);
    std::memcpy(copy.get(), s.c_str(), s.size() + 1);
    g_names.push_back(std::move(copy));
    return g_names.back().get();
}

// BEX [STRINGS]: d_englsh.h's names, and the finale backgrounds.
struct NamedString
{
    const char* name;
    const char* text;
};

const NamedString kStrings[] = {
#define X(name) {#name, name},
#include "game/d_deh_strings.inc"
#undef X
    {"BGFLATE1", "FLOOR4_8"},
    {"BGFLATE2", "SFLR6_1"},
    {"BGFLATE3", "MFLR8_4"},
    {"BGFLATE4", "MFLR8_3"},
    {"BGFLAT06", "SLIME16"},
    {"BGFLAT11", "RROCK14"},
    {"BGFLAT20", "RROCK07"},
    {"BGFLAT30", "RROCK17"},
    {"BGFLAT15", "RROCK13"},
    {"BGFLAT31", "RROCK19"},
    {"BGCASTCALL", "BOSSBACK"},
    // The quit messages after the first: Doom's, then Doom II's.
    {"QUITMSG1", doom1_endmsg[1]},
    {"QUITMSG2", doom1_endmsg[2]},
    {"QUITMSG3", doom1_endmsg[3]},
    {"QUITMSG4", doom1_endmsg[4]},
    {"QUITMSG5", doom1_endmsg[5]},
    {"QUITMSG6", doom1_endmsg[6]},
    {"QUITMSG7", doom1_endmsg[7]},
    {"QUITMSG8", doom2_endmsg[1]},
    {"QUITMSG9", doom2_endmsg[2]},
    {"QUITMSG10", doom2_endmsg[3]},
    {"QUITMSG11", doom2_endmsg[4]},
    {"QUITMSG12", doom2_endmsg[5]},
    {"QUITMSG13", doom2_endmsg[6]},
    {"QUITMSG14", doom2_endmsg[7]},
};

// String names other ports define for features this engine does not have
// (obituaries, weapon tags, skill and episode names, start-up lines):
// patches written for several ports carry them; they are skipped quietly.
bool otherPortsString(const std::string& name)
{
    for (const char* prefix : {"OB_", "TAG_", "SKILL_", "TXT_", "STARTUP"})
        if (strncasecmp(name.c_str(), prefix, std::strlen(prefix)) == 0)
            return true;
    return false;
}

// BEX [CODEPTR] and thing flags by name.
struct NamedAction
{
    const char* name;
    actionf_t action;
};

#define A(name) {#name, actionf_t(A_##name)}
const NamedAction kActions[] = {
    {"NULL", actionf_t()},
    A(Light0),
    A(WeaponReady),
    A(Lower),
    A(Raise),
    A(Punch),
    A(ReFire),
    A(FirePistol),
    A(Light1),
    A(FireShotgun),
    A(Light2),
    A(FireShotgun2),
    A(CheckReload),
    A(OpenShotgun2),
    A(LoadShotgun2),
    A(CloseShotgun2),
    A(FireCGun),
    A(GunFlash),
    A(FireMissile),
    A(Saw),
    A(FirePlasma),
    A(BFGsound),
    A(FireBFG),
    A(BFGSpray),
    A(Explode),
    A(Pain),
    A(PlayerScream),
    A(Fall),
    A(XScream),
    A(Look),
    A(Chase),
    A(FaceTarget),
    A(PosAttack),
    A(Scream),
    A(SPosAttack),
    A(VileChase),
    A(VileStart),
    A(VileTarget),
    A(VileAttack),
    A(StartFire),
    A(Fire),
    A(FireCrackle),
    A(Tracer),
    A(SkelWhoosh),
    A(SkelFist),
    A(SkelMissile),
    A(FatRaise),
    A(FatAttack1),
    A(FatAttack2),
    A(FatAttack3),
    A(BossDeath),
    A(CPosAttack),
    A(CPosRefire),
    A(TroopAttack),
    A(SargAttack),
    A(HeadAttack),
    A(BruisAttack),
    A(SkullAttack),
    A(Metal),
    A(SpidRefire),
    A(BabyMetal),
    A(BspiAttack),
    A(Hoof),
    A(CyberAttack),
    A(PainAttack),
    A(PainDie),
    A(KeenDie),
    A(BrainPain),
    A(BrainScream),
    A(BrainDie),
    A(BrainAwake),
    A(BrainSpit),
    A(SpawnSound),
    A(SpawnFly),
    A(BrainExplode),
    // MBF's
    A(Detonate),
    A(Mushroom),
    A(Die),
    A(Spawn),
    A(Turn),
    A(Face),
    A(Scratch),
    A(PlaySound),
    A(RandomJump),
    A(LineEffect),
    A(BetaSkullAttack),
    A(Stop),
    // MBF21's
    A(SpawnObject),
    A(MonsterProjectile),
    A(MonsterBulletAttack),
    A(MonsterMeleeAttack),
    A(RadiusDamage),
    A(NoiseAlert),
    A(HealChase),
    A(SeekTracer),
    A(FindTracer),
    A(ClearTracer),
    A(JumpIfHealthBelow),
    A(JumpIfTargetInSight),
    A(JumpIfTargetCloser),
    A(JumpIfTracerInSight),
    A(JumpIfTracerCloser),
    A(JumpIfFlagsSet),
    A(AddFlags),
    A(RemoveFlags),
    A(WeaponProjectile),
    A(WeaponBulletAttack),
    A(WeaponMeleeAttack),
    A(WeaponSound),
    A(WeaponAlert),
    A(WeaponJump),
    A(ConsumeAmmo),
    A(CheckAmmo),
    A(RefireTo),
    A(GunFlashTo),
};
#undef A

// MBF21: the arguments an action takes when a patch leaves them unset.
struct ActionDefaults
{
    actionf_t action;
    long args[8];
};
const ActionDefaults kActionDefaults[] = {
    {actionf_t(A_MonsterBulletAttack), {0, 0, 1, 3, 5}},
    {actionf_t(A_MonsterMeleeAttack), {3, 8, 0, 0}},
    {actionf_t(A_FindTracer), {0, 10}},
    {actionf_t(A_WeaponBulletAttack), {0, 0, 1, 5, 3}},
    {actionf_t(A_WeaponMeleeAttack), {2, 10, 1 * FRACUNIT, 0, 0}},
};

// Which frames' args a patch set (bit per arg), so that the defaults go
// to the others.
std::vector<unsigned char> g_argsSet;

// The numbers patches gave frames' Args1 and Unknown 1, as written: for the
// actions that jump, a frame's number (frameIndex), read afresh after each
// patch, as a later one may set the action or the number.
struct RawFrameArgs
{
    bool arg0 = false, misc1 = false;
    long arg0Value = 0, misc1Value = 0;
};
std::vector<RawFrameArgs> g_rawArgs; // by the frame's place

RawFrameArgs& rawArgs(long index)
{
    if (g_rawArgs.size() <= static_cast<std::size_t>(index))
        g_rawArgs.resize(static_cast<std::size_t>(index) + 1);
    return g_rawArgs[static_cast<std::size_t>(index)];
}

// The actions whose first argument is a thing to spawn, by DeHackEd's
// number (MBF21), and MBF's A_Spawn, whose Unknown 1 is.
bool spawnsByArg(const actionf_t& a)
{
    return a.mobj == A_SpawnObject || a.mobj == A_MonsterProjectile || a.psp == A_WeaponProjectile;
}

// The actions whose first argument is a frame to go to (MBF21), and MBF's
// A_RandomJump, whose Unknown 1 is.
bool jumpsByArg(const actionf_t& a)
{
    static const actionf_t kJumps[] = {
        actionf_t(A_HealChase),           actionf_t(A_JumpIfHealthBelow),
        actionf_t(A_JumpIfTargetInSight), actionf_t(A_JumpIfTargetCloser),
        actionf_t(A_JumpIfTracerInSight), actionf_t(A_JumpIfTracerCloser),
        actionf_t(A_JumpIfFlagsSet),      actionf_t(A_WeaponJump),
        actionf_t(A_CheckAmmo),           actionf_t(A_RefireTo),
        actionf_t(A_GunFlashTo)};
    for (const actionf_t& j : kJumps)
        if (a.mobj == j.mobj && a.psp == j.psp)
            return true;
    return false;
}

void translateFrameArgs()
{
    const auto inRange = [](long v) { return v >= 1 && v < kMaxIndex; };
    for (std::size_t i = 0; i < g_rawArgs.size(); ++i) {
        const RawFrameArgs raw = g_rawArgs[i];
        const actionf_t action = DEH_EditStates()[i].action;
        // (frameIndex and thingNumber may grow the tables: the frame is
        // looked up after.)
        if (raw.arg0) {
            long v = raw.arg0Value;
            if (jumpsByArg(action) && (v == 0 || inRange(v)))
                v = frameIndex(v);
            else if (spawnsByArg(action) && inRange(v))
                v = thingNumber(v);
            DEH_EditStates()[i].args[0] = v;
        }
        if (raw.misc1) {
            long v = raw.misc1Value;
            if (action.mobj == A_RandomJump && (v == 0 || inRange(v)))
                v = frameIndex(v);
            else if (action.mobj == A_Spawn && inRange(v))
                v = thingNumber(v);
            DEH_EditStates()[i].misc1 = v;
        }
    }
}

void applyArgDefaults()
{
    for (int i = 0; i < numstates; ++i) {
        state_t& st = DEH_EditStates()[i];
        const unsigned set = static_cast<std::size_t>(i) < g_argsSet.size()
                                 ? g_argsSet[static_cast<std::size_t>(i)]
                                 : 0;
        for (const ActionDefaults& d : kActionDefaults)
            if (st.action.mobj == d.action.mobj && st.action.psp == d.action.psp)
                for (int a = 0; a < 8; ++a)
                    if (!(set & (1u << a)))
                        st.args[a] = d.args[a];
    }
}

struct NamedFlag
{
    const char* name;
    unsigned bits;
};

const NamedFlag kFlags[] = {
    {"SPECIAL", MF_SPECIAL},
    {"SOLID", MF_SOLID},
    {"SHOOTABLE", MF_SHOOTABLE},
    {"NOSECTOR", MF_NOSECTOR},
    {"NOBLOCKMAP", MF_NOBLOCKMAP},
    {"AMBUSH", MF_AMBUSH},
    {"JUSTHIT", MF_JUSTHIT},
    {"JUSTATTACKED", MF_JUSTATTACKED},
    {"SPAWNCEILING", MF_SPAWNCEILING},
    {"NOGRAVITY", MF_NOGRAVITY},
    {"DROPOFF", MF_DROPOFF},
    {"PICKUP", MF_PICKUP},
    {"NOCLIP", MF_NOCLIP},
    {"SLIDE", MF_SLIDE},
    {"FLOAT", MF_FLOAT},
    {"TELEPORT", MF_TELEPORT},
    {"MISSILE", MF_MISSILE},
    {"DROPPED", MF_DROPPED},
    {"SHADOW", MF_SHADOW},
    {"NOBLOOD", MF_NOBLOOD},
    {"CORPSE", MF_CORPSE},
    {"INFLOAT", MF_INFLOAT},
    {"COUNTKILL", MF_COUNTKILL},
    {"COUNTITEM", MF_COUNTITEM},
    {"SKULLFLY", MF_SKULLFLY},
    {"NOTDMATCH", MF_NOTDMATCH},
    {"TRANSLATION", MF_TRANSLATION},
    {"TRANSLATION1", 1u << MF_TRANSSHIFT},
    {"TRANSLATION2", 2u << MF_TRANSSHIFT},
    {"UNUSED1", 1u << 28},
    {"UNUSED2", 1u << 29},
    {"UNUSED3", 1u << 30},
    {"UNUSED4", 1u << 31},
    {"TRANSLUCENT", 1u << 31}, // Boom: drawn as the shadow is
    {"TOUCHY", 1u << 28},      // MBF's (their behaviour: see p_*)
    {"BOUNCES", 1u << 29},
    {"FRIEND", 1u << 30},
};

// MBF21 Bits of things, weapons and frames.
// ID24 Bits by name.
const NamedFlag kId24Flags[] = {
    {"NORESPAWN", MF_ID24_NORESPAWN},
    {"SPECIALSTAYSSINGLE", MF_ID24_SPECIALSTAYSSINGLE},
    {"SPECIALSTAYSCOOP", MF_ID24_SPECIALSTAYSCOOP},
    {"SPECIALSTAYSDM", MF_ID24_SPECIALSTAYSDM},
};

const NamedFlag kThingFlags2[] = {
    {"LOGRAV", MF2_LOGRAV},
    {"SHORTMRANGE", MF2_SHORTMRANGE},
    {"DMGIGNORED", MF2_DMGIGNORED},
    {"NORADIUSDMG", MF2_NORADIUSDMG},
    {"FORCERADIUSDMG", MF2_FORCERADIUSDMG},
    {"HIGHERMPROB", MF2_HIGHERMPROB},
    {"RANGEHALF", MF2_RANGEHALF},
    {"NOTHRESHOLD", MF2_NOTHRESHOLD},
    {"LONGMELEE", MF2_LONGMELEE},
    {"BOSS", MF2_BOSS},
    {"MAP07BOSS1", MF2_MAP07BOSS1},
    {"MAP07BOSS2", MF2_MAP07BOSS2},
    {"E1M8BOSS", MF2_E1M8BOSS},
    {"E2M8BOSS", MF2_E2M8BOSS},
    {"E3M8BOSS", MF2_E3M8BOSS},
    {"E4M6BOSS", MF2_E4M6BOSS},
    {"E4M8BOSS", MF2_E4M8BOSS},
    {"RIP", MF2_RIP},
    {"FULLVOLSOUNDS", MF2_FULLVOLSOUNDS},
};

const NamedFlag kWeaponFlags[] = {
    {"NOTHRUST", WPF_NOTHRUST},
    {"SILENT", WPF_SILENT},
    {"NOAUTOFIRE", WPF_NOAUTOFIRE},
    {"FLEEMELEE", WPF_FLEEMELEE},
    {"AUTOSWITCHFROM", WPF_AUTOSWITCHFROM},
    {"NOAUTOSWITCHTO", WPF_NOAUTOSWITCHTO},
};

const NamedFlag kFrameFlags[] = {
    {"SKILL5FAST", STATEF_SKILL5FAST},
};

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

class Patch
{
public:
    Patch(const char* text, std::size_t length, const char* source)
        : text_(text, length), source_(source)
    {
        text_.erase(std::remove(text_.begin(), text_.end(), '\r'), text_.end());
        originalActions(); // before this patch changes anything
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

    void warn(const std::string& what)
    {
        char where[64];
        std::snprintf(where, sizeof(where), " (%s, line %d)", source_.c_str(), lineNumber_);
        g_warnings.push_back(what + where);
    }

    // A section's "Field = value" lines, up to a blank line. Calls
    // `field(name, value)`; a line that is not one ends the section (it is
    // read again as the next header).
    template <typename F>
    void fields(F field)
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
            return fields([](const std::string&, const std::string&) {});
        if (kind == "cheat") {
            warn("cheat changes are not supported");
            return fields([](const std::string&, const std::string&) {});
        }
        warn("unknown section: " + header);
        fields([](const std::string&, const std::string&) {});
    }

    void thing(long number)
    {
        if (number < 1 || number > kMaxIndex) {
            warn("no thing " + std::to_string(number));
            return fields([](const std::string&, const std::string&) {});
        }
        const int place = thingNumber(number) - 1; // (DSDHacked: its place)
        // (Looked up each time: Dropped item may grow the table.)
        auto info = [place]() -> mobjinfo_t& { return DEH_EditMobjInfo()[place]; };
        fields([&](const std::string& name, const std::string& value) {
            if (name == "bits") {
                flagsField(value, kFlags, info().flags);
                if (info().flags & (MF_TOUCHY | MF_BOUNCES | MF_FRIEND))
                    g_usesMbfFlags = true;
                return;
            }
            if (name == "mbf21 bits")
                return flagsField(value, kThingFlags2, info().flags2);
            if (name == "id24 bits")
                return flagsField(value, kId24Flags, info().id24flags);
            if (name == "translation") {
                // ID24: a 256-entry colour remap lump for its sprites.
                const int lump = W_CheckNumForName(value.c_str());
                if (lump < 0 || W_LumpLength(lump) < 256)
                    return warn("no translation " + value);
                static std::deque<std::array<unsigned char, 256>> tables;
                PER_GAME(tables);
                tables.emplace_back();
                W_ReadLumpPart(lump, 0, 256, tables.back().data());
                info().translation = tables.back().data();
                return;
            }
            if (name == "pickup message") {
                // ID24: a [STRINGS] name. The 2024 re-release's own names
                // (ID24_...) are its text files'; without them the thing's
                // usual message stays (patches replace that too).
                const NamedString* s = std::find_if(
                    std::begin(kStrings), std::end(kStrings),
                    [&](const NamedString& ns) { return strcasecmp(ns.name, value.c_str()) == 0; });
                if (s != std::end(kStrings))
                    info().pickupmessage = s->text;
                else if (strncasecmp(value.c_str(), "ID24_", 5) != 0)
                    warn("no string named " + value);
                return;
            }
            long v = 0;
            if (!parseInt(value, v)) {
                warn("not a number: " + value);
                return;
            }
            const auto i = static_cast<int>(v);
            // (A frame by its number: its place in the table.)
            const bool isFrame = name.size() > 6 && name.compare(name.size() - 6, 6, " frame") == 0;
            if (isFrame && (v < 0 || v >= kMaxIndex))
                return warn("no frame " + value);
            const int f = isFrame ? frameIndex(v) : 0;
            if (name == "blood color") {
                // DSDA-Doom's: the colour of the blood it sheds (1-8; 0 and
                // anything else red, as DSDA-Doom takes them).
                info().bloodcolor = v >= 1 && v <= 8 ? static_cast<int>(v) : 0;
                return;
            }
            if (name == "dropped item") {
                // ID24: what it leaves when it dies, by DeHackEd's number (0:
                // nothing). (thingNumber may grow the table: the thing is
                // looked up after.)
                if (v < 0 || v >= kMaxIndex)
                    return warn("no thing " + value);
                const int dropped = v == 0 ? -1 : thingNumber(v) - 1;
                DEH_EditMobjInfo()[place].droppeditem = dropped;
                return;
            }
            if (name == "id #")
                info().doomednum = i;
            else if (name == "initial frame")
                info().spawnstate = f;
            else if (name == "hit points")
                info().spawnhealth = i;
            else if (name == "first moving frame")
                info().seestate = f;
            else if (name == "alert sound")
                info().seesound = i;
            else if (name == "reaction time")
                info().reactiontime = i;
            else if (name == "attack sound")
                info().attacksound = i;
            else if (name == "injury frame")
                info().painstate = f;
            else if (name == "pain chance")
                info().painchance = i;
            else if (name == "pain sound")
                info().painsound = i;
            else if (name == "close attack frame")
                info().meleestate = f;
            else if (name == "far attack frame")
                info().missilestate = f;
            else if (name == "death frame")
                info().deathstate = f;
            else if (name == "exploding frame")
                info().xdeathstate = f;
            else if (name == "death sound")
                info().deathsound = i;
            else if (name == "speed")
                info().speed = i;
            else if (name == "width")
                info().radius = i;
            else if (name == "height")
                info().height = i;
            else if (name == "mass")
                info().mass = i;
            else if (name == "missile damage")
                info().damage = i;
            else if (name == "action sound")
                info().activesound = i;
            else if (name == "respawn frame")
                info().raisestate = f;
            else if (name == "infighting group")
                info().infighting_group = i;
            else if (name == "projectile group")
                info().projectile_group = i;
            else if (name == "splash group")
                info().splash_group = i;
            else if (name == "rip sound")
                info().ripsound = i;
            else if (name == "fast speed")
                info().altspeed = i;
            else if (name == "melee range")
                info().meleerange = i;
            else if (name == "min respawn tics")
                info().minrespawntics = i;
            else if (name == "respawn dice")
                info().respawndice = i;
            else if (name == "pickup ammo type")
                info().pickupammotype = i;
            else if (name == "pickup ammo category")
                info().pickupammocategory = i;
            else if (name == "pickup weapon type")
                info().pickupweapontype = i;
            else if (name == "pickup item type")
                info().pickupitemtype = i;
            else if (name == "pickup bonus count")
                info().pickupbonuscount = i;
            else if (name == "pickup sound")
                info().pickupsound = i;
            else
                warn("thing field '" + name + "' is not supported");
        });
    }

    // A number, or names from `table` joined by + | , or spaces.
    template <std::size_t N>
    void flagsField(const std::string& value, const NamedFlag (&table)[N], int& out)
    {
        long v = 0;
        if (parseInt(value, v)) {
            out = static_cast<int>(v);
            return;
        }
        unsigned bits = 0;
        std::string word;
        auto flush = [&] {
            if (word.empty())
                return;
            const NamedFlag* f =
                std::find_if(std::begin(table), std::end(table), [&](const NamedFlag& nf) {
                    return strcasecmp(nf.name, word.c_str()) == 0;
                });
            if (f != std::end(table))
                bits |= f->bits;
            else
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
        out = static_cast<int>(bits);
    }

    void frame(long number)
    {
        if (number < 0 || number >= kMaxIndex) {
            warn("no frame " + std::to_string(number));
            return fields([](const std::string&, const std::string&) {});
        }
        const long index = frameIndex(number); // (DSDHacked: its place)
        auto st = [index]() -> state_t& { return DEH_EditStates()[index]; };
        fields([&](const std::string& name, const std::string& value) {
            if (name == "mbf21 bits")
                return flagsField(value, kFrameFlags, st().flags);
            if (name == "tranmap") {
                // ID24: a translucency table lump the frame is drawn through.
                const int lump = W_CheckNumForName(value.c_str());
                if (lump < 0 || W_LumpLength(lump) < 256 * 256)
                    return warn("no translucency table " + value);
                st().tranmap = lump;
                return;
            }
            long v = 0;
            if (!parseInt(value, v)) {
                warn("not a number: " + value);
                return;
            }
            if (name == "sprite number") {
                if (v >= 0 && v < kMaxIndex) {
                    if (v >= numsprnames)
                        DEH_GrowSprites(static_cast<int>(v + 1));
                    st().sprite = static_cast<spritenum_t>(v);
                } else
                    warn("no sprite " + value);
            } else if (name == "sprite subnumber")
                st().frame = v;
            else if (name == "duration")
                st().tics = v;
            else if (name == "next frame") {
                if (v >= 0 && v < kMaxIndex) {
                    const int next = frameIndex(v);
                    st().nextstate = static_cast<statenum_t>(next);
                } else
                    warn("no frame " + value);
            } else if (name == "unknown 1") {
                st().misc1 = v;
                rawArgs(index).misc1 = true; // (a frame, for A_RandomJump)
                rawArgs(index).misc1Value = v;
            } else if (name == "unknown 2")
                st().misc2 = v;
            else if (startsWith(name, "args") && name.size() == 5 && name[4] >= '1' &&
                     name[4] <= '8') {
                st().args[name[4] - '1'] = v;
                if (name[4] == '1') {
                    rawArgs(index).arg0 = true; // (a frame, for the actions that jump)
                    rawArgs(index).arg0Value = v;
                }
                if (g_argsSet.size() <= static_cast<std::size_t>(index))
                    g_argsSet.resize(static_cast<std::size_t>(index) + 1);
                g_argsSet[static_cast<std::size_t>(index)] |=
                    static_cast<unsigned char>(1u << (name[4] - '1'));
            } else if (name == "codep frame" || name == "action pointer")
                st().action = originalAction(v);
            else
                warn("frame field '" + name + "' is not supported");
        });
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
            return fields([](const std::string&, const std::string&) {});
        }
        weaponinfo_t& w = DEH_EditWeaponInfo()[number];
        fields([&](const std::string& name, const std::string& value) {
            if (name == "mbf21 bits")
                return flagsField(value, kWeaponFlags, w.flags);
            if (name == "carousel icon")
                return; // ID24: the re-release's weapon wheel; there is none here
            long v = 0;
            if (!parseInt(value, v)) {
                warn("not a number: " + value);
                return;
            }
            const auto i = static_cast<int>(v);
            // (A frame by its number: its place in the table.)
            const bool isFrame = name.size() > 6 && name.compare(name.size() - 6, 6, " frame") == 0;
            if (isFrame && (v < 0 || v >= kMaxIndex))
                return warn("no frame " + value);
            const int f = isFrame ? frameIndex(v) : 0;
            if (name == "ammo type")
                w.ammo = static_cast<ammotype_t>(i);
            // DeHackEd's names for these two are swapped (Chocolate Doom).
            else if (name == "deselect frame")
                w.upstate = f;
            else if (name == "select frame")
                w.downstate = f;
            else if (name == "bobbing frame")
                w.readystate = f;
            else if (name == "shooting frame")
                w.atkstate = f;
            else if (name == "firing frame")
                w.flashstate = f;
            else if (name == "ammo per shot") {
                w.ammopershot = i;
                w.ammopershotSet = true;
            } else
                warn("weapon field '" + name + "' is not supported");
        });
    }

    void ammo(long number)
    {
        if (number < 0 || number >= NUMAMMO) {
            warn("no ammo " + std::to_string(number));
            return fields([](const std::string&, const std::string&) {});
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
        DehMisc& m = deh_internal::g_misc;
        fields([&](const std::string& name, const std::string& value) {
            long v = 0;
            if (!parseInt(value, v))
                return warn("not a number: " + value);
            const auto i = static_cast<int>(v);
            if (name == "initial health")
                m.initialHealth = i;
            else if (name == "initial bullets")
                m.initialBullets = i;
            else if (name == "max health")
                m.maxHealth = i;
            else if (name == "max armor")
                m.maxArmor = i;
            else if (name == "green armor class")
                m.greenArmorClass = i;
            else if (name == "blue armor class")
                m.blueArmorClass = i;
            else if (name == "max soulsphere")
                m.maxSoulsphere = i;
            else if (name == "soulsphere health")
                m.soulsphereHealth = i;
            else if (name == "megasphere health")
                m.megasphereHealth = i;
            else if (name == "god mode health")
                m.godModeHealth = i;
            else if (name == "idfa armor")
                m.idfaArmor = i;
            else if (name == "idfa armor class")
                m.idfaArmorClass = i;
            else if (name == "idkfa armor")
                m.idkfaArmor = i;
            else if (name == "idkfa armor class")
                m.idkfaArmorClass = i;
            else if (name == "bfg cells/shot") {
                m.bfgCellsPerShot = i;
                // (MBF21: also the BFG's ammo per shot.)
                DEH_EditWeaponInfo()[wp_bfg].ammopershot = i;
                DEH_EditWeaponInfo()[wp_bfg].ammopershotSet = true;
            } else if (name == "monsters infight")
                m.speciesInfighting = i == 221; // DeHackEd: 202 off, 221 on
            else
                warn("misc field '" + name + "' is not supported");
        });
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

    // The original's text, or a sprite, sound or music name, by its new one.
    static void replaceText(const std::string& from, const std::string& to)
    {
        const OriginalNames& names = originalNames();
        for (std::size_t i = 0; i < names.sprites.size(); ++i)
            if (names.sprites[i] == from && to.size() == 4)
                DEH_EditSpriteNames()[i] = keepName(to);
        for (std::size_t i = 0; i < names.sounds.size(); ++i)
            if (names.sounds[i] == from)
                S_sfx[i + 1].name = keepName(to);
        for (std::size_t i = 0; i < names.music.size(); ++i)
            if (names.music[i] == from)
                S_music[i + 1].name = keepName(to);
        g_text[from] = to;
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
            const NamedString* s =
                std::find_if(std::begin(kStrings), std::end(kStrings), [&](const NamedString& ns) {
                    return strcasecmp(ns.name, name.c_str()) == 0;
                });
            if (s == std::end(kStrings)) {
                if (!otherPortsString(name))
                    warn("no string named " + name);
                return;
            }
            replaceText(s->text, text);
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
            const NamedAction* a =
                std::find_if(std::begin(kActions), std::end(kActions), [&](const NamedAction& na) {
                    return strcasecmp(na.name, name.c_str()) == 0;
                });
            if (a == std::end(kActions))
                return warn("code pointer A_" + name + " is not supported");
            DEH_EditStates()[place].action = a->action;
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
    template <typename F>
    void bexLines(F handle)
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

const char* DEH_StringNamed(const char* name)
{
    for (const NamedString& ns : kStrings)
        if (strcasecmp(ns.name, name) == 0)
            return DEH_String(ns.text);
    return nullptr;
}

const char* DEH_String(const char* original)
{
    if (!original || g_text.empty())
        return original;
    const auto it = g_text.find(original);
    return it == g_text.end() ? original : it->second.c_str();
}

namespace {
// FNV-1a over every patch applied, in order (DEH_Fingerprint).
std::uint32_t g_fingerprint = 2166136261u;
} // namespace

void DEH_Apply(const char* text, std::size_t length, const char* source)
{
    for (std::size_t i = 0; i < length; ++i)
        g_fingerprint = (g_fingerprint ^ static_cast<unsigned char>(text[i])) * 16777619u;
    Patch(text, length, source).apply();
    applyArgDefaults();
    translateFrameArgs();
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

void DEH_LoadLumps()
{
    for (int lump = 0; lump < W_NumLumps(); ++lump) {
        if (strncasecmp(lumpinfo[lump].name, "DEHACKED", 8) != 0)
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
    return g_usesMbfFlags;
}

const std::vector<std::string>& DEH_Warnings()
{
    return g_warnings;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_warnings, g_frameIndex, g_fingerprint, g_thingNumber, g_usesMbfFlags, g_declaresMbf21,
         g_text, g_names, g_argsSet, g_rawArgs, deh_internal::g_misc);

} // namespace engine
