// SPDX-License-Identifier: GPL-2.0-or-later
//
// PSP entry point: wires the native backends into the platform registry and
// hands control to the engine.
//
#include "PspAudio.h"
#include "PspFileSystem.h"
#include "PspInput.h"
#include "PspNetwork.h"
#include "PspSaveStorage.h"
#include "PspSystem.h"
#include "PspRenderer3D.h"
#include "PspVideo.h"

#include "game/doom_main.h"

#include <pspkernel.h>

#include <cstring>
#include <string>

PSP_MODULE_INFO("DOOM", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
// Give the C heap all user memory except 1 MiB for kernel-side allocations
// (threads, utility dialogs). The zone allocator carves its block out of it.
PSP_HEAP_SIZE_KB(-1024);

int main(int argc, char** argv)
{
    // Started by restart(): its mark taken off the arguments (the engine
    // never sees it).
    bool restarted = false;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], psp::PspSystem::kRestartedArgument) == 0) {
            restarted = true;
            for (int j = i; j + 1 < argc; ++j)
                argv[j] = argv[j + 1];
            --argc;
            break;
        }

    static psp::PspSystem system;
    static psp::PspFileSystem fileSystem(argc > 0 ? argv[0] : nullptr);
    static psp::PspVideo video;
    static psp::PspRenderer3D renderer3d(video);
    static psp::PspAudio audio;
    static psp::PspInput input;
    static psp::PspSaveStorage saveStorage;
    static psp::PspNetwork network;

    system.setExecutablePath(argc > 0 ? argv[0] : nullptr);
    system.setRestarted(restarted);
    system.boot();
    input.init();
    // The log (doom.log; the timings too, with SHOW FPS) in DEBUG/, made
    // only when something is written with LOGGING on.
    system.setLogFolder(&fileSystem, fileSystem.saveDirectory() + "DEBUG/");

    platform::Services services;
    services.system = &system;
    services.fileSystem = &fileSystem;
    services.video = &video;
    services.audio = &audio;
    services.input = &input;
    services.saveStorage = &saveStorage;
    services.network = &network;
    services.renderer3d = &renderer3d;
    platform::install(services);

    return engine::run(argc, argv);
}
