// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/startup.h"

#include <cstdint>

#include "core/info.h"
#include "core/m_argv.h"
#include "game/d_autotest.h"
#include "game/d_cache.h"
#include "game/d_catalog.h"
#include "game/d_diag.h"
#include "game/d_iwad.h"
#include "game/d_mods.h"
#include "game/d_synclog.h"
#include "game/m_misc.h"
#include "game/m_settings.h"
#include "launcher/install/installation.h"
#include "launcher/arguments.h"
#include "launcher/launcher.h"
#include "launcher/freedoom/offer.h"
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
    // The loading wheel, until the launcher's first frame; not when CACHE ALL
    // GAMES goes on with its next game (its progress screen shows that).
    if (DC_PrepareLeft() == 0)
        L_Loader().begin();
    const std::uint64_t began = platform::system().microseconds();
    Catalog catalog = D_BuildCatalog([](int /*done*/, int /*total*/) { L_Loader().tick(); });
    const CatalogCacheUse use = D_CatalogCacheUse();
    I_Printf("catalog: %d WADs, %d read, %d unchanged (catalog.cache), in %d ms\n", use.wads,
             use.read, use.wads - use.read,
             static_cast<int>((platform::system().microseconds() - began) / 1000));
    if (!D_CatalogPlayable(catalog)) {
        L_Loader().finish();
        // Nothing to play: Freedoom offered (GET FREEDOOM); if it came, the
        // catalogue made again.
        if (!launcher::L_OfferFreedoom())
            return launch; // D_IdentifyGame says what is missing
        L_Loader().begin();
        catalog = D_BuildCatalog([](int /*done*/, int /*total*/) { L_Loader().tick(); });
        if (!D_CatalogPlayable(catalog)) {
            L_Loader().finish();
            return launch;
        }
    }
    std::vector<std::string> netArgs;
    const CatalogEntry entry = D_RunLauncher(catalog, netArgs);
    L_Loader().finish(); // (CACHE ALL GAMES' next: handed over at once)
    // ONLINE (joining, or HOST A GAME): the network game's arguments (sys/i_net).
    L_AddArguments(netArgs);
    D_SetLaunch(entry);
    launch.files = entry.files;
    launch.deh = entry.dehFiles;
    launch.firstMap = entry.firstMap;
    for (const CatalogMod& mod : entry.mods)
        launch.mods.push_back({mod.files, mod.dehFiles});
    I_Printf("launcher: %s%s%s\n", D_EntryTitle(entry).c_str(), entry.version.empty() ? "" : " ",
             entry.version.c_str());
    return launch;
}

} // namespace

Launch L_Choose(Installation& installation)
{
    const std::uint64_t started = platform::system().microseconds();
    // 1. The arguments, read and checked.
    L_ReadArguments();
    AT_Init();
    SL_Init();

    // Screens and the player's settings first: the launcher draws with them.
    INFO_Init(); // the game tables, before any DEHACKED patch

    // Which build wrote the log (logs from the Memory Stick, read later, are
    // told apart by it).
#ifdef DOOM_SMALL_COLD
    const char* const note = " (small cold code: -Os)"; // (CMakeLists: DOOM_SMALL_COLD)
#else
    const char* const note = "";
#endif
    I_Printf("PSP DOOM %s%s, built %s %s\n", DOOM_PSP_VERSION, note, __DATE__, __TIME__);
    I_Printf("V_Init: allocate screens.\n");
    V_Init();

    // 2. The settings: loaded, completed, checked.
    I_Printf("M_LoadDefaults: Load system defaults.\n");
    M_LoadDefaults(); // load before initing other systems
    installation.checkSettings();
    Validation().checkSettings();
    platform::system().setLogging(M_Settings().debug_logging != 0);
    D_DiagStart(); // (LOGGING: the machine, the settings)

    I_Printf("start: began at %llu ms, settings read %d ms later\n",
             static_cast<unsigned long long>(started / 1000),
             static_cast<int>((platform::system().microseconds() - started) / 1000));

    // 3. What to play.
    return choose();
}

} // namespace engine
