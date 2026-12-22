// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/d_synclog.h"
#include "core/per_game.h"

#include "core/doomdef.h"
#include "game/m_misc.h"
#include "game/g_game.h"
#include "render/r_state.h"
#include "core/doomstat.h"
#include "core/m_random.h"
#include "sys/i_system.h"
#include "core/m_argv.h"
#include "play/p_play.h"
#include "render/v_video.h"

#include "platform/Platform.h"
#include "game/g_session.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <memory>
#include <string>

namespace engine {


namespace {

std::unique_ptr<platform::File> g_log;
// -synclog's file, created at the first line (a run that plays no tic,
// such as the launcher's after a game, keeps the last one).
std::string g_logPath;
int g_roundTripTic = -1;
int g_dumpFrameTic = -1;

class Fnv1a
{
public:
    void add(std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i) {
            hash_ = (hash_ ^ (v & 0xff)) * 16777619u;
            v >>= 8;
        }
    }
    void addBytes(const std::uint8_t* p, std::size_t n)
    {
        for (std::size_t i = 0; i < n; ++i)
            hash_ = (hash_ ^ p[i]) * 16777619u;
    }
    std::uint32_t value() const { return hash_; }

private:
    std::uint32_t hash_ = 2166136261u;
};

void writeLine(char kind, int tic, std::uint32_t hash)
{
    if (!g_log) {
        g_log = platform::fileSystem().open(g_logPath, platform::File::Mode::Write);
        if (!g_log)
            I_Error("SL_Init: cannot create %s", g_logPath.c_str());
    }
    char line[32];
    const int n =
        std::snprintf(line, sizeof(line), "%c %d %08x\n", kind, tic, static_cast<unsigned>(hash));
    g_log->write(line, static_cast<std::size_t>(n));
}

} // namespace

void SL_Init()
{
    g_dumpFrameTic = M_ParmInt("-dumpframe", g_dumpFrameTic);
    g_roundTripTic = M_ParmInt("-roundtrip", g_roundTripTic);

    const int p = M_CheckParm("-synclog");
    if (!p || p >= myargc - 1)
        return;
    g_logPath = platform::fileSystem().saveDirectory() + myargv[p + 1] + ".sync";
    I_Printf("SL_Init: logging to %s\n", g_logPath.c_str());
}

// Hash of the simulation state. The per-tic log uses the base form; the
// save/load round trip adds the world (sectors, specials) and leaves out
// what a load legitimately resets (tic counter, RNG position).
static std::uint32_t SL_StateHash(bool forRoundTrip)
{
    Fnv1a h;
    if (!forRoundTrip) {
        h.add(static_cast<std::uint32_t>(G_Session().gametic));
        // (M_Random is each console's own in a network game: wipes,
        // sounds. The game's, P_Random, is the same on all.)
        if (!G_Session().netgame)
            h.add(static_cast<std::uint32_t>(M_RandomIndex()));
        h.add(static_cast<std::uint32_t>(P_RandomIndex()));
    }
    for (const mobj_t* mo : P_Mobjs()) {
        h.add(mo->type);
        h.add(mo->x);
        h.add(mo->y);
        h.add(mo->z);
        h.add(mo->momx);
        h.add(mo->momy);
        h.add(mo->momz);
        h.add(mo->angle);
        h.add(static_cast<std::uint32_t>(mo->state - states));
        h.add(mo->tics);
        h.add(mo->flags);
        h.add(mo->health);
        h.add(mo->movedir);
        h.add(mo->reactiontime);
    }
    for (int i = 0; i < MAXPLAYERS; ++i) {
        if (!G_Session().playeringame[i])
            continue;
        const player_t& pl = players[i];
        h.add(pl.health);
        h.add(pl.armorpoints);
        h.add(pl.readyweapon);
        h.add(pl.viewz);
        h.add(pl.killcount);
        h.add(pl.itemcount);
        for (int a : pl.ammo)
            h.add(a);
    }
    if (forRoundTrip) {
        // The maps finished this game (saved since version 7).
        std::uint32_t finished = 0;
        for (int map = 1; map <= 32; ++map)
            if (G_MapVisited(map))
                finished |= 1u << (map - 1);
        h.add(finished);
    }
    if (forRoundTrip) {
        for (int i = 0; i < P_Level().sectors.size(); ++i) {
            const sector_t& sec = P_Level().sectors[i];
            h.add(sec.floorheight);
            h.add(sec.ceilingheight);
            h.add(sec.lightlevel);
            h.add(sec.special);
            h.add(sec.specialdata != nullptr);
            // Boom's: the ceiling's own mover, scrolled flats, stairs.
            h.add(sec.ceilingdata != nullptr);
            h.add(sec.floor_xoffs);
            h.add(sec.floor_yoffs);
            h.add(sec.ceiling_xoffs);
            h.add(sec.ceiling_yoffs);
            h.add(static_cast<std::uint32_t>(sec.stairlock));
            h.add(static_cast<std::uint32_t>(sec.tint)); // ID24
        }
        for (int i = 0; i < P_Level().sides.size(); ++i) {
            h.add(P_Level().sides[i].textureoffset);
            h.add(P_Level().sides[i].rowoffset);
        }
        // Sector specials: kind and stasis of each, in list order.
        for (thinker_t* th : P_Thinkers()) {
            // Removed this tic (unlinked lazily next tic): never saved.
            if (th->thinksAs<mobj_t>() || th->isRemoved())
                continue;
            h.add(th->isStopped() ? 0u : static_cast<std::uint32_t>(th->kind));
        }
    }
    return h.value();
}

void SL_Tick()
{
    if (G_Session().gamestate != GS_LEVEL)
        return;

    if (g_roundTripTic >= 0 && G_Session().gametic == g_roundTripTic) {
        const std::uint32_t before = SL_StateHash(true);
        const std::vector<byte> image = G_SaveGameToBuffer("ROUNDTRIP");
        if (!G_LoadGameFromBuffer(image.data(), image.size()))
            I_Error("roundtrip: save image rejected");
        const std::uint32_t after = SL_StateHash(true);
        I_Printf("roundtrip: tic %d, %u bytes, state %08x -> %08x %s\n", g_roundTripTic,
                 static_cast<unsigned>(image.size()), static_cast<unsigned>(before),
                 static_cast<unsigned>(after), before == after ? "MATCH" : "MISMATCH");
        I_Quit();
    }

    if (g_logPath.empty())
        return;
    writeLine('T', G_Session().gametic, SL_StateHash(false));
}

void SL_Frame()
{
    if (G_Session().gametic == g_dumpFrameTic) {
        char name[32];
        std::snprintf(name, sizeof(name), "frame%d.pcx", G_Session().gametic);
        M_ScreenShotTo((platform::fileSystem().saveDirectory() + name).c_str());
    }
    if (g_logPath.empty())
        return;
    Fnv1a h;
    // (What is shown: a row's SCREENWIDTH, not the rest of its pitch.)
    for (int y = 0; y < SCREENHEIGHT; ++y)
        h.addBytes(screens[0] + y * SCREENPITCH, static_cast<std::size_t>(SCREENWIDTH));
    writeLine('F', G_Session().gametic, h.value());
}

bool SL_NeedsSoftwareFrames()
{
    return !g_logPath.empty() || g_dumpFrameTic >= 0;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_dumpFrameTic, g_roundTripTic, g_log, g_logPath);

} // namespace engine
