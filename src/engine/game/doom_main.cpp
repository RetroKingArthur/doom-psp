// SPDX-License-Identifier: GPL-2.0-or-later
#include "game/doom_main.h"

#include "game/d_main.h"
#include "core/m_argv.h"

namespace engine {

int run(int argc, char** argv)
{
    M_SetArgs(argc, argv);
    D_DoomMain(); // never returns: exits through I_Quit / I_Error
    return 0;
}

} // namespace engine
