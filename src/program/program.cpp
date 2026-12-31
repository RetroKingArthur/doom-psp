// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/v_art.h"
#include "program/program.h"

#include "core/m_argv.h"
#include "game/d_session.h"
#include "launcher/games/install/installation.h"
#include "launcher/games/choice.h"
#include "launcher/startup.h"
#include "platform/Platform.h"
#include "sys/i_busy.h"

namespace program {

void run(int argc, char** argv, NextArguments next)
{
    // Once: long reads keep the loading wheel turning, and the files the
    // program needs are there.
    platform::fileSystem().setReadWait(&engine::I_BusyTick);
    engine::art::init(); // (before the first loading wheel: its letters)
    engine::M_SetArgs(argc, argv);
    engine::Installation installation;
    installation.checkFiles();

    for (;;) {
        // From here to the launcher's screens, or a game's first frame,
        // the console does not sleep (launcher, d_main).
        platform::system().keepAwake(true);
        const engine::Launch launch = engine::L_Choose(installation);
        // (Its screenshots kept as its: the entry just chosen, launch.txt's.)
        platform::video().setScreenshotTag(engine::launcher::rememberedKey());
        engine::D_PlayGame(launch);
        platform::video().setScreenshotTag("");
        if (next && !next(argc, argv))
            platform::system().exit();
        engine::M_SetArgs(argc, argv);
    }
}

} // namespace program
