// SPDX-License-Identifier: GPL-2.0-or-later
#include "play/p_predict.h"

#include "core/doomstat.h"
#include "core/per_game.h"
#include "play/d_player.h"
#include "play/p_level.h"
#include "play/p_local.h"
#include "play/p_mobj.h"

namespace engine {

namespace {

bool g_predicting = false;

// The thing back in its sector's and its block's lists where it was, between
// the neighbours it had (nothing else moved meanwhile: they are next to each
// other again).
void relink(mobj_t* mo)
{
    if (!(mo->flags & MF_NOSECTOR)) {
        if (mo->sprev)
            mo->sprev->snext = mo;
        else
            mo->subsector->sector->thinglist = mo;
        if (mo->snext)
            mo->snext->sprev = mo;
    }
    if (!(mo->flags & MF_NOBLOCKMAP)) {
        const int blockx = (mo->x - P_Level().bmaporgx) >> MAPBLOCKSHIFT;
        const int blocky = (mo->y - P_Level().bmaporgy) >> MAPBLOCKSHIFT;
        const bool inMap = blockx >= 0 && blockx < bmapwidth && blocky >= 0 && blocky < bmapheight;
        if (mo->bprev)
            mo->bprev->bnext = mo;
        else if (inMap)
            blocklinks[blocky * bmapwidth + blockx] = mo;
        if (mo->bnext)
            mo->bnext->bprev = mo;
    }
}

PredictedPlace placeOf(const player_t* player)
{
    return {player->mo->x, player->mo->y, player->viewz, player->mo->angle};
}

} // namespace

bool P_Predicting()
{
    return g_predicting;
}

bool P_PredictPlayer(player_t* player, const ticcmd_t* cmds, int count, PredictedPlace& before,
                     PredictedPlace& after)
{
    mobj_t* mo = player->mo;
    if (count <= 0 || !mo || player->playerstate != PST_LIVE || mo->reactiontime > 0)
        return false;

    // Kept: the player, its thing, the move code's globals, the level's time
    // (the view's bob follows it).
    const player_t keptPlayer = *player;
    const mobj_t keptMo = *mo;
    const boolean keptOnground = P_Onground();
    const int keptLeveltime = P_LevelState().leveltime;
    P_MapKeepMoveState();
    P_MapUtilKeepMoveState();

    // Each command as a tic would run it: the player's think, then its
    // thing's (P_Ticker's order), the level's time on by one.
    g_predicting = true;
    before = placeOf(player);
    for (int i = 0; i < count; ++i) {
        if (i == count - 1)
            before = placeOf(player);
        player->cmd = cmds[i];
        P_PlayerMoveOnly(player);
        P_MobjMoveOnly(mo);
        ++P_EditLevelState().leveltime;
    }
    after = placeOf(player);
    g_predicting = false;

    // All put back: the thing out of where the moves took it, as it was,
    // into its lists where it was.
    P_UnsetThingPosition(mo);
    *mo = keptMo;
    relink(mo);
    *player = keptPlayer;
    P_SetOnground(keptOnground);
    P_EditLevelState().leveltime = keptLeveltime;
    P_MapRestoreMoveState();
    P_MapUtilRestoreMoveState();
    return true;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_predicting);

} // namespace engine
