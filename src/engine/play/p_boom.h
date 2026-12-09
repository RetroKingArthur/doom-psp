// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's line specials (p_boom.cpp), for Boom maps (P_Level().boom; see
// p_spec.h). The original games' dispatchers (p_spec, p_switch) call
// these for what they do not know.
//
#pragma once

#include "play/p_play.h"

namespace engine {

// Boom refuses tag 0 on lines that would otherwise act on every untagged
// sector, except where it has a meaning (manual doors, lights, exits...).
bool P_CheckTag(const line_t* line);

// Whether monsters may cross / use a line with a Boom special.
bool P_BoomMonsterCrossable(int special);
bool P_BoomMonsterUsable(int special);

// Whether a special teleports (UMAPINFO boss actions cannot).
bool P_IsTeleportSpecial(int special);

// Walk-over, switch and gun lines past the original games'. Use returns
// whether the line was one.
void P_BoomCrossLine(line_t* line, int side, mobj_t* thing);
bool P_BoomUseLine(line_t* line, int side, mobj_t* thing);
void P_BoomShootLine(line_t* line, mobj_t* thing);

// At level start: the sectors drawn with another's heights (242) or
// light (213, 261) or sky (271, 272), and translucent lines (260).
void P_SpawnBoomTransfers();

} // namespace engine
