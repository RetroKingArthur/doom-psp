// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/doom_main.h"

#include "game/d_session.h"

namespace engine {

int run(int argc, char** argv, bool (*nextArguments)(int&, char**&))
{
    D_PlayGames(argc, argv, nextArguments); // (ends through I_Quit, I_Error)
}

} // namespace engine
