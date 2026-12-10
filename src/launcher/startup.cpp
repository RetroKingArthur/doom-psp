// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/startup.h"

#include "core/info.h"
#include "core/m_argv.h"
#include "game/d_autotest.h"
#include "game/d_catalog.h"
#include "game/d_iwad.h"
#include "game/d_synclog.h"
#include "game/m_misc.h"
#include "game/m_settings.h"
#include "launcher/install/installation.h"
#include "launcher/arguments.h"
#include "launcher/launcher.h"
#include "launcher/choice.h"
#include "launcher/loader.h"
#include "platform/Platform.h"
#include "render/v_video.h"
#include "sys/i_system.h"
#include "launcher/validation/validation.h"

namespace engine {

using launcher::L_Loader;

namespace {

// The launcher's screens: what to play, unless -iwad says.
Launch choose()
{
    Launch launch;
    if (M_CheckParm("-iwad"))
        return launch;
    // The loading screen, until the launcher's first frame: in the look of
    // the game played last (CURRENTLY PLAYING, else the last chosen) if it is
    // still there, else of the first Doom game found.
    for (const std::string& key :
         {launcher::keyIn(launcher::playingPath()), launcher::rememberedKey()})
        if (key.rfind("game:", 0) == 0) {
            const std::string iwad = platform::fileSystem().dataDirectory() + key.substr(5);
            if (platform::fileSystem().exists(iwad)) {
                L_Loader().useGame(iwad);
                break;
            }
        }
    L_Loader().show("FINDING YOUR GAMES");
    const std::vector<CatalogGroup> catalog =
        D_BuildCatalog([](int wads, const std::string& path, bool doomGame) {
            if (doomGame)
                L_Loader().useGame(path);
            L_Loader().show("FINDING YOUR GAMES", wads);
        });
    if (!D_CatalogPlayable(catalog))
        return launch; // D_IdentifyGame says what is missing
    std::vector<std::string> netArgs;
    const CatalogEntry* entry = &D_RunLauncher(catalog, netArgs);
    // ONLINE (joining, or HOST A GAME): the network game's arguments (sys/i_net).
    L_AddArguments(netArgs);
    D_SetLaunch(*entry);
    launch.files = entry->files;
    launch.deh = entry->dehFiles;
    launch.firstMap = entry->firstMap;
    I_Printf("launcher: %s%s%s\n", entry->title.c_str(), entry->version.empty() ? "" : " ",
             entry->version.c_str());
    return launch;
}

} // namespace

Launch L_StartUp()
{
    // 1. The installation's files first (doomargs.txt among them: its master
    // server is read with the other arguments).
    Installation installation;
    installation.checkFiles();
    // 2. The arguments, read and checked.
    L_ReadArguments();
    AT_Init();
    SL_Init();

    // Screens and the player's settings first: the launcher draws with them.
    INFO_Init(); // the game tables, before any DEHACKED patch

    // Which build wrote the log (logs from the Memory Stick, read later, are
    // told apart by it).
    I_Printf("PSP DOOM %s, built %s %s\n", DOOM_PSP_VERSION, __DATE__, __TIME__);
    I_Printf("V_Init: allocate screens.\n");
    V_Init();

    // 3. The settings: loaded, completed, checked.
    I_Printf("M_LoadDefaults: Load system defaults.\n");
    M_LoadDefaults(); // load before initing other systems
    installation.checkSettings();
    Validation().checkSettings();
    platform::system().setLogging(M_Settings().debug_logging != 0);

    // 4. What to play.
    return choose();
}

} // namespace engine
