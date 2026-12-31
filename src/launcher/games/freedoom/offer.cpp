// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/games/freedoom/offer.h"

#include "launcher/games/freedoom/freedoom.h"
#include "launcher/loader.h"
#include "sys/i_busy.h"
#include "sys/i_net.h"
#include "sys/i_system.h"

#include <cstdio>

namespace engine::launcher {

namespace {

// Circle, newly down since the last look (the button that answered the
// dialog may still be down).
class StopButton
{
public:
    bool pressed()
    {
        const std::uint32_t buttons = platform::input().poll().buttons;
        const std::uint32_t down = buttons & ~previous_;
        previous_ = buttons;
        return (down & static_cast<std::uint32_t>(platform::PadButton::East)) != 0;
    }

private:
    std::uint32_t previous_ = ~0u;
};

void say(const char* format, const std::string& text)
{
    char message[512];
    std::snprintf(message, sizeof message, format, text.c_str());
    platform::system().showMessage(message);
}

} // namespace

bool L_OfferFreedoom()
{
    auto& system = platform::system();
    auto& files = platform::fileSystem();
    const FreedoomRelease& release = FreedoomPinned();
    char question[512];
    std::snprintf(question, sizeof question,
                  "No games were found in %s\n\n"
                  "Freedoom %s is a free game for this engine, two of them: Phase 1 "
                  "and Phase 2. Download it from github.com/freedoom (%d MB) over "
                  "Wi-Fi and install it now?\n\n"
                  "(While it downloads, Circle stops it.)",
                  files.dataDirectory().c_str(), release.version.c_str(),
                  static_cast<int>((release.size + (1 << 20) - 1) >> 20));
    if (!system.askYesNo(question))
        return false;

    // The Wi-Fi: the system's dialog draws on its own (no wheel meanwhile).
    StopButton stop;
    if (!I_WifiConnect([&stop, &system]() {
            if (system.quitRequested())
                system.exit();
            return !stop.pressed();
        })) {
        say("%s", "No Wi-Fi connection: is the Wi-Fi switch on?\n\n"
                  "Freedoom was not downloaded. Its WADs can also be copied into the "
                  "WADS folder over USB.");
        return false;
    }

    L_Loader().begin();
    I_BusySetText("DOWNLOADING FREEDOOM");
    FreedoomInstall install(release, files.saveDirectory(), files.dataDirectory());
    int shownPercent = -1;
    FreedoomInstall::State state = FreedoomInstall::State::Downloading;
    while ((state = install.poll(20000)) == FreedoomInstall::State::Downloading ||
           state == FreedoomInstall::State::Installing) {
        if (system.quitRequested())
            system.exit();
        if (state == FreedoomInstall::State::Installing) {
            I_BusySetText("INSTALLING FREEDOOM");
        } else if (stop.pressed()) {
            install.stop();
        } else if (install.total() > 0) {
            const int percent = static_cast<int>(install.got() * 100 / install.total());
            if (percent != shownPercent) {
                shownPercent = percent;
                char text[40];
                std::snprintf(text, sizeof text, "DOWNLOADING FREEDOOM %d%%", percent);
                I_BusySetText(text);
            }
        }
        L_Loader().tick();
    }
    I_BusySetText(nullptr);
    L_Loader().finish();

    if (state != FreedoomInstall::State::Done) {
        say("Freedoom was not installed: %s\n\nNothing of it was kept. Try again at the "
            "next start, or copy its WADs into the WADS folder over USB.",
            install.error());
        return false;
    }
    say("%s", "Freedoom is installed: Freedoom: Phase 1 and Phase 2 are in the "
              "game list now.");
    return true;
}

} // namespace engine::launcher
