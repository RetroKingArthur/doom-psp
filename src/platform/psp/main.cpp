// SPDX-License-Identifier: GPL-2.0-or-later
//
// PSP entry point: wires the native backends into the platform registry and
// hands control to the engine.
//
#include "PspAudio.h"
#include "PspCrash.h"
#include "PspFileSystem.h"
#include "PspInput.h"
#include "PspNetwork.h"
#include "PspSaveStorage.h"
#include "PspShots.h"
#include "PspSystem.h"
#include "PspRenderer3D.h"
#include "PspVideo.h"

#include "program/program.h"

#include <pspkernel.h>

#include <string>

PSP_MODULE_INFO("DOOM", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
// Give the C heap all user memory except 1152 KB for kernel-side allocations
// (threads, utility dialogs, the Wi-Fi's modules and buffers). The zone allocator carves its block out of it.
PSP_HEAP_SIZE_KB(-1152);

int main(int argc, char** argv)
{
    static psp::PspSystem system;
    static psp::PspFileSystem fileSystem(argc > 0 ? argv[0] : nullptr);
    static psp::PspVideo video;
    static psp::PspRenderer3D renderer3d(video);
    static psp::PspAudio audio;
    static psp::PspInput input;
    static psp::PspSaveStorage saveStorage;
    static psp::PspNetwork network;

    system.boot();
    input.init();
    // (The save's buffer: kept, low, where there is memory to spare. The 3D
    // scene's memory: its own there too, else from the game's zone only
    // while the hardware draws.)
    psp::PspSaveStorage::keepMemory(system.spareMemory());
    renderer3d.setRoomyCheck([] { return system.zoneMadeRoomy(); });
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
    // The sound button: a screenshot when tapped (after the services: its
    // log line).
    psp::shots::watch();
    psp::crash::watch();

    program::run(argc, argv);
}
