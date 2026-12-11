// SPDX-License-Identifier: GPL-2.0-or-later
#include "program/program.h"

#include "core/m_argv.h"
#include "game/d_session.h"
#include "launcher/install/installation.h"
#include "launcher/startup.h"
#include "platform/Platform.h"
#include "sys/i_busy.h"

namespace program {

void run(int argc, char** argv, NextArguments next)
{
    // Once: long reads keep the loading wheel turning, and the files the
    // program needs are there.
    platform::fileSystem().setReadWait(&engine::I_BusyTick);
    engine::M_SetArgs(argc, argv);
    engine::Installation installation;
    installation.checkFiles();

    for (;;) {
        engine::D_PlayGame(engine::L_Choose(installation));
        if (next && !next(argc, argv))
            platform::system().exit();
        engine::M_SetArgs(argc, argv);
    }
}

} // namespace program
