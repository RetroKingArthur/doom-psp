// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/startup.h"

#include <cstdint>

#include "core/info.h"
#include "core/m_argv.h"
#include "game/d_autotest.h"
#include "game/d_cache.h"
#include "game/d_catalog.h"
#include "game/d_iwad.h"
#include "game/d_synclog.h"
#include "game/m_misc.h"
#include "game/m_settings.h"
#include "launcher/install/installation.h"
#include "launcher/arguments.h"
#include "launcher/launcher.h"
#include "launcher/loader.h"
#include "platform/Platform.h"
#include "render/v_video.h"
#include "sys/i_busy.h"
#include "sys/i_system.h"
#include "launcher/validation/validation.h"

namespace engine {

using launcher::L_Loader;

namespace {

// A long read waiting on the Memory Stick: the loading wheel turns
// meanwhile.
void whileReading()
{
    I_BusyTick();
}

// The launcher's screens: what to play, unless -iwad says.
Launch choose()
{
    Launch launch;
    if (M_CheckParm("-iwad"))
        return launch;
    // The loading wheel, until the launcher's first frame; not when CACHE ALL
    // GAMES goes on with its next game (its progress screen shows that).
    if (DC_PrepareLeft() == 0)
        L_Loader().begin();
    const std::uint64_t began = platform::system().microseconds();
    const std::vector<CatalogGroup> catalog =
        D_BuildCatalog([](int /*done*/, int /*total*/) { L_Loader().tick(); });
    const CatalogCacheUse use = D_CatalogCacheUse();
    I_Printf("catalog: %d WADs, %d read, %d unchanged (catalog.cache), in %d ms\n", use.wads,
             use.read, use.wads - use.read,
             static_cast<int>((platform::system().microseconds() - began) / 1000));
    if (!D_CatalogPlayable(catalog)) {
        L_Loader().finish();
        return launch; // D_IdentifyGame says what is missing
    }
    std::vector<std::string> netArgs;
    const CatalogEntry* entry = &D_RunLauncher(catalog, netArgs);
    L_Loader().finish(); // (CACHE ALL GAMES' next: handed over at once)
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
    // Long reads keep the screen moving (from the loading screen to the
    // last level's wheel).
    platform::fileSystem().setReadWait(&whileReading);
    const std::uint64_t started = platform::system().microseconds();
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

    I_Printf("start: began at %llu ms, settings read %d ms later\n",
             static_cast<unsigned long long>(started / 1000),
             static_cast<int>((platform::system().microseconds() - started) / 1000));

    // 4. What to play.
    return choose();
}

} // namespace engine
