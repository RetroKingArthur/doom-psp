// SPDX-License-Identifier: GPL-2.0-or-later
//
// Boom's generalized line specials (p_genlin.cpp), for Boom maps
// (P_Level().boom; see p_spec.h).
//
#pragma once

#include "play/p_play.h"

namespace engine {

// Whether a line special is a generalized one (0x2F80 to 0x7FFF).
bool P_IsGeneralized(int special);

// A thing crossing / using / shooting a generalized line: acts if its
// trigger and who may use it allow. Cross returns whether the special is
// a generalized one (handled here either way); use whether the line was
// used, as P_UseSpecialLine.
bool P_CrossGeneralizedLine(line_t* line, mobj_t* thing, bool bossAction);
bool P_UseGeneralizedLine(line_t* line, mobj_t* thing, int side, bool bossAction);
void P_ShootGeneralizedLine(line_t* line, mobj_t* thing);

} // namespace engine
