// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's line specials past the original games' (142 to 272, and 78), for
// Boom maps (P_Rules().boom): the walk-over, switch and gun lines that
// fill out every action as W1, WR, S1 and SR, and its new actions
// (elevators, silent teleporters, texture changes, the instant toggle
// floor...). Numbers and behaviour as in Boom 2.02 (TeamTNT, 1998) and
// PrBoom+'s complevel 9.
//
#include "play/p_boom.h"

#include "core/doomstat.h"
#include "game/g_game.h"
#include "play/p_local.h"
#include "render/r_main.h"
#include <cstring>
#include "wad/w_wad.h"
#include "sound/s_sound.h"
#include "play/p_rules.h"

namespace engine {

bool P_CheckTag(const line_t* line)
{
    if (line->tag)
        return true;
    // ID24's music changers and resetting exits act on no sector.
    if ((line->special >= 2057 && line->special <= 2074) ||
        (line->special >= 2087 && line->special <= 2098))
        return true;

    switch (line->special) {
    case 1: // manual doors
    case 26:
    case 27:
    case 28:
    case 31:
    case 32:
    case 33:
    case 34:
    case 117:
    case 118:

    case 139: // lights (all sectors with tag 0 is what they mean)
    case 170:
    case 79:
    case 35:
    case 138:
    case 171:
    case 81:
    case 13:
    case 192:
    case 169:
    case 80:
    case 12:
    case 194:
    case 173:
    case 157:
    case 104:
    case 193:
    case 172:
    case 156:
    case 17:

    case 195: // thing teleporters
    case 174:
    case 97:
    case 39:
    case 126:
    case 125:
    case 210:
    case 209:
    case 208:
    case 207:

    case 11: // exits
    case 52:
    case 197:
    case 51:
    case 124:
    case 198:

    case 48: // scrolling walls
    case 85:
        return true;

    default:
        return false;
    }
}

bool P_BoomMonsterCrossable(int special)
{
    switch (special) {
    case 207: // silent teleporters
    case 208:
    case 243: // line to line
    case 244:
    case 262:
    case 263:
    case 264:
    case 265:
    case 266:
    case 267:
    case 268:
    case 269:
        return true;
    default:
        return false;
    }
}

bool P_IsTeleportSpecial(int special)
{
    switch (special) {
    case 39:
    case 97:
    case 125:
    case 126:
    case 174:
    case 195:
    case 207:
    case 208:
    case 209:
    case 210:
    case 243:
    case 244:
    case 262:
    case 263:
    case 264:
    case 265:
    case 266:
    case 267:
    case 268:
    case 269:
        return true;
    default:
        return false;
    }
}

// ID24's tint lines: the tagged sectors drawn with the colormap the line's
// front side names (its upper texture, crossed or used from the front; its
// lower one from the back).
static void P_SetTint(line_t* line, int side)
{
    const side_t& front = P_Level().sides[line->sidenum[0]];
    const short colormap = side ? front.bottomcolormap : front.topcolormap;
    for (int s = -1; (s = P_FindSectorFromLineTag(line, s)) >= 0;)
        P_Level().sectors[s].tint = std::max<short>(colormap, 0);
}

// ID24's music changers (2057-2068, 2087-2098; in each six W1, WR, S1,
// SR, G1, GR): the track the line's front side names (its upper texture,
// used from the front; its lower one from the back) plays, looping
// (2057-2062, 2087-2092) or once; without one, 2087-2098 bring back the
// level's own music.
static bool P_IsMusicChanger(int special)
{
    return (special >= 2057 && special <= 2068) || (special >= 2087 && special <= 2098);
}

static void P_ChangeMusic(line_t* line, int side)
{
    const int special = line->special;
    const int first = special >= 2087 ? 2087 : 2057;
    const bool loops = special - first < 6;
    const bool resets = special >= 2087;
    const side_t& front = P_Level().sides[line->sidenum[0]];
    const int lump = side ? front.bottommusic : front.topmusic;
    if (lump >= 0) {
        char name[9] = {};
        std::memcpy(name, lumpinfo[lump].name, 8);
        S_ChangeLevelMusic(name, loops);
    } else if (resets) {
        S_ResetLevelMusic();
    }
}

// ID24's resetting exits: 2069-2071 the normal exit, 2072-2074 the
// secret one (W1, S1, G1); not for a dead player.
static bool P_ResettingExit(line_t* line, mobj_t* thing, int kind)
{
    const int special = line->special;
    if (special < 2069 || special > 2074 || (special - 2069) % 3 != kind)
        return false;
    if (thing->player && thing->player->health > 0)
        G_ExitLevelResettingInventory(special >= 2072);
    return true;
}

// Which of W1, WR, S1, SR, G1, GR a music changer is (0-5).
static int P_MusicChangerKind(int special)
{
    return (special - (special >= 2087 ? 2087 : 2057)) % 6;
}

void P_BoomCrossLine(line_t* line, int side, mobj_t* thing)
{
    // Walk once: the special is used up when it did something.
    auto once = [line](int done) {
        if (done)
            line->special = 0;
    };
    const bool monster = !thing->player;

    if (P_ResettingExit(line, thing, 0))
        return;
    if (P_IsMusicChanger(line->special)) {
        const int kind = P_MusicChangerKind(line->special);
        if (kind <= 1 && !monster) {
            P_ChangeMusic(line, side);
            if (kind == 0)
                line->special = 0;
        }
        return;
    }
    switch (line->special) {
    case 2076: // ID24 W1 / WR: tint
    case 2077:
        if (monster)
            break;
        P_SetTint(line, side);
        if (line->special == 2076)
            line->special = 0;
        break;
    // W1
    case 142:
        once(EV_DoFloor(line, raiseFloor512));
        break;
    case 143:
        once(EV_DoPlat(line, raiseAndChange, 24));
        break;
    case 144:
        once(EV_DoPlat(line, raiseAndChange, 32));
        break;
    case 145:
        once(EV_DoCeiling(line, lowerToFloor));
        break;
    case 146:
        once(EV_DoDonut(line));
        break;
    case 199:
        once(EV_DoCeiling(line, lowerToLowest));
        break;
    case 200:
        once(EV_DoCeiling(line, lowerToMaxFloor));
        break;
    case 207:
        once(EV_SilentTeleport(line, side, thing));
        break;
    case 153:
        once(EV_DoChange(line, trigChangeOnly));
        break;
    case 239:
        once(EV_DoChange(line, numChangeOnly));
        break;
    case 219:
        once(EV_DoFloor(line, lowerFloorToNearest));
        break;
    case 227:
        once(EV_DoElevator(line, elevateUp));
        break;
    case 231:
        once(EV_DoElevator(line, elevateDown));
        break;
    case 235:
        once(EV_DoElevator(line, elevateCurrent));
        break;
    case 243:
        once(EV_SilentLineTeleport(line, side, thing, false));
        break;
    case 262:
        once(EV_SilentLineTeleport(line, side, thing, true));
        break;
    case 264:
        if (monster)
            once(EV_SilentLineTeleport(line, side, thing, true));
        break;
    case 266:
        if (monster)
            once(EV_SilentLineTeleport(line, side, thing, false));
        break;
    case 268:
        if (monster)
            once(EV_SilentTeleport(line, side, thing));
        break;

    // WR
    case 147:
        EV_DoFloor(line, raiseFloor512);
        break;
    case 148:
        EV_DoPlat(line, raiseAndChange, 24);
        break;
    case 149:
        EV_DoPlat(line, raiseAndChange, 32);
        break;
    case 150:
        EV_DoCeiling(line, silentCrushAndRaise);
        break;
    case 151:
        EV_DoCeiling(line, raiseToHighest);
        EV_DoFloor(line, lowerFloorToLowest);
        break;
    case 152:
        EV_DoCeiling(line, lowerToFloor);
        break;
    case 256:
        EV_BuildStairs(line, build8);
        break;
    case 257:
        EV_BuildStairs(line, turbo16);
        break;
    case 155:
        EV_DoDonut(line);
        break;
    case 156:
        EV_StartLightStrobing(line);
        break;
    case 157:
        EV_TurnTagLightsOff(line);
        break;
    case 201:
        EV_DoCeiling(line, lowerToLowest);
        break;
    case 202:
        EV_DoCeiling(line, lowerToMaxFloor);
        break;
    case 208:
        EV_SilentTeleport(line, side, thing);
        break;
    case 212:
        EV_DoPlat(line, toggleUpDn, 0);
        break;
    case 154:
        EV_DoChange(line, trigChangeOnly);
        break;
    case 240:
        EV_DoChange(line, numChangeOnly);
        break;
    case 220:
        EV_DoFloor(line, lowerFloorToNearest);
        break;
    case 228:
        EV_DoElevator(line, elevateUp);
        break;
    case 232:
        EV_DoElevator(line, elevateDown);
        break;
    case 236:
        EV_DoElevator(line, elevateCurrent);
        break;
    case 244:
        EV_SilentLineTeleport(line, side, thing, false);
        break;
    case 263:
        EV_SilentLineTeleport(line, side, thing, true);
        break;
    case 265:
        if (monster)
            EV_SilentLineTeleport(line, side, thing, true);
        break;
    case 267:
        if (monster)
            EV_SilentLineTeleport(line, side, thing, false);
        break;
    case 269:
        if (monster)
            EV_SilentTeleport(line, side, thing);
        break;
    default:
        break;
    }
}

bool P_BoomMonsterUsable(int special)
{
    switch (special) {
    case 174: // switch teleporters
    case 195:
    case 209: // silent ones
    case 210:
        return true;
    default:
        return false;
    }
}

bool P_BoomUseLine(line_t* line, int side, mobj_t* thing)
{
    // S1: the switch is used up when it did something; SR: it springs back.
    auto once = [line](int done) {
        if (done)
            P_ChangeSwitchTexture(line, 0);
    };
    auto again = [line](int done) {
        if (done)
            P_ChangeSwitchTexture(line, 1);
    };
    auto always = [line](int useAgain) { P_ChangeSwitchTexture(line, useAgain); };

    if (line->special >= 2069 && line->special <= 2074 && (line->special - 2069) % 3 == 1) {
        if (!thing->player || thing->player->health <= 0)
            return false;
        P_ChangeSwitchTexture(line, 0);
        P_ResettingExit(line, thing, 1);
        return true;
    }
    if (P_IsMusicChanger(line->special)) {
        const int kind = P_MusicChangerKind(line->special);
        if (kind < 2 || kind > 3 || !thing->player)
            return false;
        P_ChangeMusic(line, side);
        always(kind == 3);
        return true;
    }
    switch (line->special) {
    case 2078: // ID24 S1 / SR: tint
    case 2079:
        if (!thing->player)
            return false;
        P_SetTint(line, side);
        always(line->special == 2079);
        return true;
    // S1
    case 158:
        once(EV_DoFloor(line, raiseToTexture));
        break;
    case 159:
        once(EV_DoFloor(line, lowerAndChange));
        break;
    case 160:
        once(EV_DoFloor(line, raiseFloor24AndChange));
        break;
    case 161:
        once(EV_DoFloor(line, raiseFloor24));
        break;
    case 162:
        once(EV_DoPlat(line, perpetualRaise, 0));
        break;
    case 163:
        EV_StopPlat(line);
        always(0);
        break;
    case 164:
        once(EV_DoCeiling(line, fastCrushAndRaise));
        break;
    case 165:
        once(EV_DoCeiling(line, silentCrushAndRaise));
        break;
    case 166:
        once(EV_DoCeiling(line, raiseToHighest) || EV_DoFloor(line, lowerFloorToLowest));
        break;
    case 167:
        once(EV_DoCeiling(line, lowerAndCrush));
        break;
    case 168:
        once(EV_CeilingCrushStop(line));
        break;
    case 169:
        EV_LightTurnOn(line, 0);
        always(0);
        break;
    case 170:
        EV_LightTurnOn(line, 35);
        always(0);
        break;
    case 171:
        EV_LightTurnOn(line, 255);
        always(0);
        break;
    case 172:
        EV_StartLightStrobing(line);
        always(0);
        break;
    case 173:
        EV_TurnTagLightsOff(line);
        always(0);
        break;
    case 174:
        once(EV_Teleport(line, side, thing));
        break;
    case 175:
        once(EV_DoDoor(line, close30ThenOpen));
        break;
    case 189:
        once(EV_DoChange(line, trigChangeOnly));
        break;
    case 203:
        once(EV_DoCeiling(line, lowerToLowest));
        break;
    case 204:
        once(EV_DoCeiling(line, lowerToMaxFloor));
        break;
    case 209:
        once(EV_SilentTeleport(line, side, thing));
        break;
    case 241:
        once(EV_DoChange(line, numChangeOnly));
        break;
    case 221:
        once(EV_DoFloor(line, lowerFloorToNearest));
        break;
    case 229:
        once(EV_DoElevator(line, elevateUp));
        break;
    case 233:
        once(EV_DoElevator(line, elevateDown));
        break;
    case 237:
        once(EV_DoElevator(line, elevateCurrent));
        break;

    // SR
    case 78:
        again(EV_DoChange(line, numChangeOnly));
        break;
    case 176:
        again(EV_DoFloor(line, raiseToTexture));
        break;
    case 177:
        again(EV_DoFloor(line, lowerAndChange));
        break;
    case 178:
        again(EV_DoFloor(line, raiseFloor512));
        break;
    case 179:
        again(EV_DoFloor(line, raiseFloor24AndChange));
        break;
    case 180:
        again(EV_DoFloor(line, raiseFloor24));
        break;
    case 181:
        EV_DoPlat(line, perpetualRaise, 0);
        always(1);
        break;
    case 182:
        EV_StopPlat(line);
        always(1);
        break;
    case 183:
        again(EV_DoCeiling(line, fastCrushAndRaise));
        break;
    case 184:
        again(EV_DoCeiling(line, crushAndRaise));
        break;
    case 185:
        again(EV_DoCeiling(line, silentCrushAndRaise));
        break;
    case 186:
        again(EV_DoCeiling(line, raiseToHighest) || EV_DoFloor(line, lowerFloorToLowest));
        break;
    case 187:
        again(EV_DoCeiling(line, lowerAndCrush));
        break;
    case 188:
        again(EV_CeilingCrushStop(line));
        break;
    case 190:
        again(EV_DoChange(line, trigChangeOnly));
        break;
    case 191:
        again(EV_DoDonut(line));
        break;
    case 192:
        EV_LightTurnOn(line, 0);
        always(1);
        break;
    case 193:
        EV_StartLightStrobing(line);
        always(1);
        break;
    case 194:
        EV_TurnTagLightsOff(line);
        always(1);
        break;
    case 195:
        again(EV_Teleport(line, side, thing));
        break;
    case 196:
        again(EV_DoDoor(line, close30ThenOpen));
        break;
    case 205:
        again(EV_DoCeiling(line, lowerToLowest));
        break;
    case 206:
        again(EV_DoCeiling(line, lowerToMaxFloor));
        break;
    case 210:
        again(EV_SilentTeleport(line, side, thing));
        break;
    case 211:
        again(EV_DoPlat(line, toggleUpDn, 0));
        break;
    case 222:
        again(EV_DoFloor(line, lowerFloorToNearest));
        break;
    case 230:
        again(EV_DoElevator(line, elevateUp));
        break;
    case 234:
        again(EV_DoElevator(line, elevateDown));
        break;
    case 238:
        again(EV_DoElevator(line, elevateCurrent));
        break;
    case 258:
        again(EV_BuildStairs(line, build8));
        break;
    case 259:
        again(EV_BuildStairs(line, turbo16));
        break;
    default:
        return false;
    }
    return true;
}

void P_SpawnBoomTransfers()
{
    LevelArray<sector_t> sectors = P_Level().sectors;
    for (int i = 0; i < P_Level().lines.size(); i++) {
        line_t* l = &P_Level().lines[i];
        const int control =
            static_cast<int>(P_Level().sides[l->sidenum[0]].sector - P_Level().sectors);
        switch (l->special) {
        case 242: { // drawn with the line's sector's heights (deep water...)
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                sectors[s].heightsec = control;
            // ...and the colormaps its side names, for a view below, between
            // and above them.
            const side_t& side = P_Level().sides[l->sidenum[0]];
            sectors[control].bottommap = std::max<short>(side.bottomcolormap, 0);
            sectors[control].midmap = std::max<short>(side.midcolormap, 0);
            sectors[control].topmap = std::max<short>(side.topcolormap, 0);
            break;
        }
        case 2075: // ID24: the tagged sectors drawn with the colormap named above
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                sectors[s].tint = std::max<short>(P_Level().sides[l->sidenum[0]].topcolormap, 0);
            break;
        case 213: // floor light from the line's sector
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                sectors[s].floorlightsec = control;
            break;
        case 261: // ceiling light
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                sectors[s].ceilinglightsec = control;
            break;
        case 271: // sky from the line's upper texture
        case 272: // mirrored
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;)
                sectors[s].skyline = i;
            break;
        // ID24: the tagged sectors' flats offset by the line (2048 floor,
        // 2049 ceiling, 2050 both; 2054-2056 also rotated: below).
        case 2048:
        case 2049:
        case 2050:
        case 2054:
        case 2055:
        case 2056: {
            const bool floor = l->special != 2049 && l->special != 2055;
            const bool ceiling = l->special != 2048 && l->special != 2054;
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;) {
                if (floor) {
                    sectors[s].floor_xoffs -= l->dx;
                    sectors[s].floor_yoffs += l->dy;
                }
                if (ceiling) {
                    sectors[s].ceiling_xoffs -= l->dx;
                    sectors[s].ceiling_yoffs += l->dy;
                }
                // 2054-2056: then turned by the line's angle.
                if (l->special >= 2054) {
                    const angle_t angle = R_PointToAngle2(0, 0, l->dx, l->dy);
                    if (floor)
                        sectors[s].floor_rotation -= angle;
                    if (ceiling)
                        sectors[s].ceiling_rotation -= angle;
                }
            }
            break;
        }
        case 2051: // rotated by the line's angle: floor, ceiling, both
        case 2052:
        case 2053: {
            const angle_t angle = R_PointToAngle2(0, 0, l->dx, l->dy);
            for (int s = -1; (s = P_FindSectorFromLineTag(l, s)) >= 0;) {
                if (l->special != 2052)
                    sectors[s].floor_rotation -= angle;
                if (l->special != 2051)
                    sectors[s].ceiling_rotation -= angle;
            }
            break;
        }
        case 260: { // translucent middle texture, on the line or the tagged ones
            const int lump = P_Level().sides[l->sidenum[0]].tranmaplump;
            if (!l->tag) {
                l->translucent = true;
                l->tranlump = lump;
                break;
            }
            for (line_t& other : P_Level().lines)
                if (other.tag == l->tag) {
                    other.translucent = true;
                    other.tranlump = lump;
                }
            break;
        }
        default:
            break;
        }
    }
}

void P_BoomShootLine(line_t* line, mobj_t* thing)
{
    if (line->special >= 2069 && line->special <= 2074 && (line->special - 2069) % 3 == 2) {
        if (thing->player && thing->player->health > 0) {
            P_ChangeSwitchTexture(line, 0);
            P_ResettingExit(line, thing, 2);
        }
        return;
    }
    if (P_IsMusicChanger(line->special)) {
        const int kind = P_MusicChangerKind(line->special);
        if (kind >= 4 && thing->player) {
            P_ChangeMusic(line, P_PointOnLineSide(thing->x, thing->y, line));
            P_ChangeSwitchTexture(line, kind == 5);
        }
        return;
    }
    switch (line->special) {
    case 2080: // ID24 G1 / GR: tint (the side the shot came from)
    case 2081:
        if (!thing->player)
            break;
        P_SetTint(line, P_PointOnLineSide(thing->x, thing->y, line));
        P_ChangeSwitchTexture(line, line->special == 2081);
        break;
    case 197: // G1 exit
        P_ChangeSwitchTexture(line, 0);
        G_ExitLevel();
        break;
    case 198: // G1 secret exit
        P_ChangeSwitchTexture(line, 0);
        G_SecretExitLevel();
        break;
    default:
        break;
    }
}

} // namespace engine
