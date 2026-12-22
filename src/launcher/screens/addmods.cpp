// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: GET MODS: its tab ADD MODS: level packs and mods from a
// computer or a phone on the same Wi-Fi, through its browser (upload/server).
// What it is for; Start: the page opened, its address on the screen, and how
// it goes; closed again, the launcher looks at its files if any changed.
//
#include "launcher/launcher_class.h"
#include "launcher/upload/art.h"

namespace engine::launcher {

// The catalogue's files, for the page: what each is, and the games' own WADs
// (kept as they are).
auto Launcher::knownFiles() const -> std::vector<UploadServer::Known>
{
    const std::string& data = platform::fileSystem().dataDirectory();
    std::vector<UploadServer::Known> known;
    const auto add = [&](const std::string& path, const std::string& title, const char* kind,
                         bool keep) {
        if (path.compare(0, data.size(), data) == 0)
            known.push_back({path.substr(data.size()), title, kind, keep});
    };
    for (const auto& [key, e] : plain_) {
        if (!e.iwad.empty() && e.files.empty())
            add(e.iwad, e.title, "game", true);
        for (const std::string& file : e.files)
            add(file, e.title, "addon", false);
    }
    for (const CatalogMaps& m : catalog_.maps)
        for (const std::string& file : m.files)
            add(file, m.title, "maps", false);
    for (const CatalogMod& m : catalog_.mods)
        for (const auto* files : {&m.files, &m.dehFiles})
            for (const std::string& file : *files)
                add(file, m.title, "mod", false);
    return known;
}

auto Launcher::bringUpWifi(platform::PadButton cancel) -> bool
{
    status_ = "CONNECTING TO THE NETWORK...";
    showFrame();                  // (shown at once: the network's modules take a while to load)
    std::uint32_t previous = ~0u; // (the button that started it is still down)
    const auto progress = [&]() {
        if (platform::system().quitRequested())
            platform::system().exit();
        if (!I_WifiTrying().empty())
            status_ = "CONNECTING TO " + upperCase(I_WifiTrying()) + "...";
        showFrame();
        const std::uint32_t buttons = platform::input().poll().buttons;
        const std::uint32_t pressed = buttons & ~previous;
        previous = buttons;
        return (pressed & static_cast<std::uint32_t>(cancel)) == 0;
    };
    const bool up = platform::network() && I_WifiConnect(progress);
    status_.clear();
    return up;
}

auto Launcher::openUpload(platform::PadButton cancel) -> void
{
    uploadNote_.clear();
    stopArmed_ = false;
    platform::Network* network = platform::network();
    platform::NetAddress own;
    if (!getModsOnline(cancel) || !network->localAddress(own)) {
        getMods_.note.clear();
        uploadNote_ = "NO WI-FI CONNECTION: IS ITS SWITCH ON?";
        return;
    }
    // (The web's own port, so that the address is all there is to type; else
    // another.)
    std::uint16_t port = 80;
    auto listener = network->listen(port);
    if (!listener)
        listener = network->listen(port = 8080);
    if (!listener) {
        uploadNote_ = "THE PAGE COULD NOT BE OPENED";
        return;
    }
    uploadHost_ = std::to_string(own.bytes[0]) + "." + std::to_string(own.bytes[1]) + "." +
                  std::to_string(own.bytes[2]) + "." + std::to_string(own.bytes[3]) +
                  (port == 80 ? "" : ":" + std::to_string(port));
    // (Its graphics: the game's chosen in the list, if it has any; its
    // letters and colours: the launcher's font's.)
    const std::string iwad = lookOf(entry().iwad).ok ? entry().iwad : fallback_;
    const std::string font = fontWadShown();
    upload_ = std::make_unique<UploadServer>(std::move(listener), uploadHost_, knownFiles(),
                                             [iwad, font]() { return UploadArt(iwad, font); });
    I_Printf("launcher: ADD MODS at http://%s\n", uploadHost_.c_str());
}

auto Launcher::closeUpload() -> void
{
    if (!upload_)
        return;
    const int taken = upload_->taken();
    I_Printf("launcher: ADD MODS: %d files taken\n", taken);
    filesChanged_ = filesChanged_ || upload_->changed();
    upload_.reset();
    stopArmed_ = false;
    if (!filesChanged_)
        return;
    refreshCatalog();
    listMyMods();
    listModsHere();
    if (taken)
        sayGetMods(std::to_string(taken) + (taken == 1 ? " FILE" : " FILES") +
                       " ADDED: SEE MY MODS",
                   true);
}

auto Launcher::drawAddMods(const Look& look) -> void
{
    const auto centred = [&look](int y, const std::string& text, const std::uint8_t* colour) {
        const std::string shown = fit(look, text, SCREENWIDTH - 16);
        drawText(look, (SCREENWIDTH - textWidth(look, shown)) / 2, y, shown, colour);
    };
    if (!upload_) {
        int y = kListTop + 2;
        centred(y, "PUT YOUR OWN LEVEL PACKS AND MODS", look.white);
        centred(y += kRowHeight, "ON THE PSP WITHOUT A CABLE", look.white);
        y += kRowHeight;
        static const char* const kSteps[][2] = {
            {"1", "PRESS START: A PAGE OPENS ON THIS PSP"},
            {"2", "TYPE ITS ADDRESS IN THE BROWSER OF A"},
            {"", "PHONE OR COMPUTER ON THE SAME WI-FI"},
            {"3", "DROP WADS, ZIPS OR FOLDERS THERE"},
        };
        for (const auto& step : kSteps) {
            y += kRowHeight;
            drawText(look, 16, y, step[0], look.gold);
            drawText(look, 28, y, step[1], look.grey);
        }
        centred(y += 2 * kRowHeight, "THE PAGE ALSO RENAMES, MOVES, DELETES,", nullptr);
        centred(y += kRowHeight, "AND SAVES THEM TO YOUR COMPUTER", nullptr);
        Footer footer{uploadNote_,
                      Tone::Warn,
                      {{V_BackButton(), "BACK"}, {PadGlyph::Start, "OPEN THE PAGE"}}};
        if (uploadNote_.empty() || !status_.empty())
            getModsNote(look, footer);
        drawFooter(look, footer);
        return;
    }
    int y = kListTop;
    centred(y, "ON A PHONE OR COMPUTER ON THIS WI-FI,", look.white);
    centred(y += kRowHeight, "OPEN THIS ADDRESS IN THE BROWSER:", look.white);
    centred(y += 2 * kRowHeight, "HTTP://" + uploadHost_, look.gold);
    centred(y += 2 * kRowHeight, "THEN DROP LEVEL PACKS AND MODS THERE:", look.white);
    centred(y += kRowHeight, "WADS, ZIPS OR FOLDERS", look.white);
    y += 2 * kRowHeight;
    const int taken = upload_->taken();
    if (upload_->busy()) {
        centred(y, upperCase(upload_->file()) + "  " + std::to_string(upload_->percent()) + "%",
                look.gold);
        // How far, as a bar.
        constexpr int kWide = 200, kHigh = 4;
        const int left = (SCREENWIDTH - kWide) / 2;
        const int full = kWide * upload_->percent() / 100;
        const int lit = nearest(look.playpal, 240, 184, 64);
        const int unlit = nearest(look.playpal, 60, 50, 45);
        for (int row = y + kRowHeight; row < y + kRowHeight + kHigh; ++row)
            for (int x = 0; x < kWide; ++x)
                screens[0][row * SCREENPITCH + left + x] =
                    static_cast<std::uint8_t>(x < full ? lit : unlit);
    } else if (taken) {
        centred(y, std::to_string(taken) + (taken == 1 ? " FILE ADDED" : " FILES ADDED"),
                look.gold);
    } else {
        centred(y, upload_->visited() ? "THE PAGE IS OPEN" : "WAITING FOR YOUR BROWSER...",
                look.grey);
    }
    const std::string note =
        stopArmed_ ? "A FILE IS ARRIVING: " + button(V_BackButton()) + " AGAIN STOPS IT"
                   : "ONLY ON YOUR WI-FI, WHILE THIS IS OPEN";
    drawFooter(look, {note,
                      stopArmed_ ? Tone::Warn : Tone::Grey,
                      {{V_BackButton(), taken || upload_->changed() ? "DONE" : "CLOSE"}}});
}

auto Launcher::handleAddMods(const Input& in) -> bool
{
    if (!upload_) {
        if (!in.down(platform::PadButton::Start) && !in.down(in.confirm))
            return false;
        openUpload(in.cancel);
        return true;
    }
    // (Most of the time is the files': the screen a few times a second.)
    upload_->poll(upload_->busy() ? 120000 : 5000);
    platform::system().noteActivity();
    if (!upload_->busy())
        stopArmed_ = false;
    const bool leaves = in.back || in.down(platform::PadButton::Start) ||
                        in.down(platform::PadButton::LShoulder) ||
                        in.down(platform::PadButton::RShoulder);
    platform::NetAddress own;
    if (!platform::network()->localAddress(own)) {
        // (Out of reach, its switch, a sleep.)
        closeUpload();
        uploadNote_ = "THE WI-FI CONNECTION WAS LOST";
    } else if (leaves && upload_->busy() && !stopArmed_) {
        stopArmed_ = true;
    } else if (leaves) {
        closeUpload();
        // (L and R go on to the other tab at once.)
        return !in.down(platform::PadButton::LShoulder) && !in.down(platform::PadButton::RShoulder);
    }
    return true;
}

} // namespace engine::launcher
