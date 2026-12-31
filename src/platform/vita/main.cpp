// SPDX-License-Identifier: GPL-2.0-or-later
//
// Vita entry point: wires the Vita's backends into the platform registry
// and hands control to the engine.
//
// Not yet here: sound (silent for now), ad hoc (the network: Wi-Fi only).
//
#include "Gxm.h"
#include "VitaFileSystem.h"
#include "VitaInput.h"
#include "VitaNetwork.h"
#include "VitaRenderer3D.h"
#include "VitaSaveStorage.h"
#include "VitaSystem.h"
#include "VitaVideo.h"

#include "program/program.h"

#include <string>

// The C heap: the game's zone (VitaSystem) and all else. (The Vita gives a
// game far more; the graphics' memory is apart.)
extern "C" {
unsigned int _newlib_heap_size_user = 128u * 1024 * 1024;
// The main thread's stack (the system's default is small): the engine's
// own, as the PSP's 512 KiB and more (the hardware view's geometry, built
// at a level's start, keeps whole floors on it).
unsigned int sceUserMainThreadStackSize = 4u * 1024 * 1024;
}

namespace {

// No sound yet: the engine plays silence.
class SilentAudio final : public platform::Audio
{
public:
    bool start(platform::AudioSource&, int) override { return false; }
    void stop() override {}
    int sampleRate() const override { return 44100; }
};

} // namespace

int main(int argc, char** argv)
{
    static vita::VitaSystem system;
    static vita::VitaFileSystem fileSystem;
    static vita::VitaVideo video;
    static vita::VitaRenderer3D renderer3d(video);
    static SilentAudio audio;
    static vita::VitaInput input;
    static vita::VitaSaveStorage saveStorage(fileSystem);
    static vita::VitaNetwork network;

    system.boot();
    input.init();
    system.setLogFolder(fileSystem.saveDirectory() + "DEBUG/");
    // The GPU's messages in the log, its compiled shaders kept on the card.
    static const std::string shaders = fileSystem.saveDirectory() + "SHADERS/";
    vita::Gxm::instance().setShaderFolder(shaders.c_str());
    vita::Gxm::instance().setLog([](const char* message) { system.log(message); });

    platform::Services services;
    services.system = &system;
    services.fileSystem = &fileSystem;
    services.video = &video;
    services.audio = &audio;
    services.input = &input;
    services.saveStorage = &saveStorage;
    services.renderer3d = &renderer3d;
    services.network = &network;
    platform::install(services);

    program::run(argc, argv);
}
