// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher: OPTIONS: GALLERY: the screenshots (the sound button's), the
// newest first: small on a grid; Cross, one on the whole screen in its own
// colours (the display draws it behind the launcher's frame,
// Video::drawBehind); Square, and Square again, deletes it.
//
#include "launcher/launcher_class.h"

#include "launcher/gallery/png_read.h"

namespace engine::launcher {

namespace {

constexpr int kThumbWidth = 96, kThumbHeight = 54, kGap = 8;
constexpr int kShownWidth = 480, kShownHeight = 272, kShownStride = 512;

bool isPng(const std::string& name)
{
    return name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".png") == 0;
}

} // namespace

struct Launcher::Gallery
{
    std::string folder;
    std::vector<std::string> files; // the newest first
    int at = 0;
    bool full = false;
    int armed = -1; // the one Square was pressed on once
    // Small ones, in the look's colours (empty: could not be read).
    std::map<std::string, std::vector<std::uint8_t>> thumbs;
    const Look* thumbsFor = nullptr;
    // The one on the whole screen.
    std::vector<std::uint32_t> shown;
    std::string shownFile;
    bool shownOk = false;
    std::string note;
};

auto Launcher::openGallery() -> void
{
    if (!gallery_)
        gallery_ = std::make_shared<Gallery>();
    Gallery& g = *gallery_;
    g.folder = platform::video().screenshotFolder();
    g.files.clear();
    if (!g.folder.empty())
        for (const std::string& name : platform::fileSystem().list(g.folder))
            if (isPng(name))
                g.files.push_back(name);
    std::sort(g.files.begin(), g.files.end(),
              [](const std::string& a, const std::string& b) { return a > b; });
    g.at = std::clamp(g.at, 0, std::max(0, static_cast<int>(g.files.size()) - 1));
    g.armed = -1;
    g.full = g.full && !g.files.empty();
}

// Leaving it: the pictures' memory given back.
auto Launcher::closeGallery() -> void
{
    gallery_.reset();
}

auto Launcher::galleryColumns() -> int
{
    return std::max(1, (SCREENWIDTH - 16 + kGap) / (kThumbWidth + kGap));
}

// One small one made (the first missing of those in view): one a frame,
// each a moment's reading of its file.
auto Launcher::makeThumb(const Look& look) -> void
{
    Gallery& g = *gallery_;
    if (g.thumbsFor != &look) {
        g.thumbs.clear();
        g.thumbsFor = &look;
    }
    const int perPage = galleryColumns() * 2;
    const int first = g.at / perPage * perPage;
    for (int i = first; i < first + perPage && i < static_cast<int>(g.files.size()); ++i) {
        const std::string& name = g.files[static_cast<std::size_t>(i)];
        if (g.thumbs.count(name))
            continue;
        std::vector<std::uint32_t> rgb(static_cast<std::size_t>(kThumbWidth) * kThumbHeight);
        std::vector<std::uint8_t>& thumb = g.thumbs[name];
        if (!ReadPng(g.folder + name, kThumbWidth, kThumbHeight, kThumbWidth, rgb.data()))
            return;
        // In the palette shown, each colour looked for once.
        std::map<std::uint32_t, std::uint8_t> nearestTo;
        thumb.resize(rgb.size());
        for (std::size_t p = 0; p < rgb.size(); ++p) {
            const std::uint32_t c = rgb[p] & 0xf8fcf8u; // (5-6-5 bits are enough)
            auto found = nearestTo.find(c);
            if (found == nearestTo.end())
                found = nearestTo
                            .emplace(c, static_cast<std::uint8_t>(
                                            nearest(look.playpal, static_cast<int>(c & 0xff),
                                                    static_cast<int>(c >> 8 & 0xff),
                                                    static_cast<int>(c >> 16 & 0xff))))
                            .first;
            thumb[p] = found->second;
        }
        return;
    }
}

auto Launcher::drawGallery(const Look& look) -> void
{
    Gallery& g = *gallery_;
    const bool any = !g.files.empty();
    const std::string name = any ? g.files[static_cast<std::size_t>(g.at)].substr(
                                       0, g.files[static_cast<std::size_t>(g.at)].size() - 4)
                                 : "";
    const bool armed = any && g.armed == g.at;
    Footer footer;
    footer.note =
        armed             ? button(PadGlyph::Square) + " AGAIN DELETES " + name
        : !g.note.empty() ? g.note
        : any ? name + ": " + std::to_string(g.at + 1) + " OF " + std::to_string(g.files.size())
              : "";
    footer.tone = armed || !g.note.empty() ? Tone::Warn : Tone::Grey;
    if (g.full && any) {
        // The whole screen its own; the frame see-through but for the
        // bottom lines.
        const std::string& file = g.files[static_cast<std::size_t>(g.at)];
        if (g.shownFile != file) {
            g.shown.assign(static_cast<std::size_t>(kShownStride) * kShownHeight, 0xff000000u);
            g.shownOk =
                ReadPng(g.folder + file, kShownWidth, kShownHeight, kShownStride, g.shown.data());
            g.shownFile = file;
        }
        const int key = galleryKey(look);
        const int bar = nearest(look.playpal, 0, 0, 0) == key ? nearest(look.playpal, 8, 8, 8)
                                                              : nearest(look.playpal, 0, 0, 0);
        std::memset(screens[0], key, static_cast<std::size_t>(SCREENPITCH) * SCREENHEIGHT);
        std::memset(screens[0] + (kFooterTop - 2) * SCREENPITCH, bar,
                    static_cast<std::size_t>(SCREENPITCH) * (SCREENHEIGHT - kFooterTop + 2));
        if (!g.shownOk || !platform::video().drawBehind(g.shown.data(), kShownWidth, kShownHeight,
                                                        kShownStride, key)) {
            std::memset(screens[0], bar, static_cast<std::size_t>(SCREENPITCH) * (kFooterTop - 2));
            const std::string why = g.shownOk ? "NOT SHOWN HERE" : "IT CANNOT BE READ";
            drawText(look, (SCREENWIDTH - textWidth(look, why)) / 2, 90, why, look.grey);
        }
        footer.hints = {
            {PadGlyph::LeftRight, "NEXT"}, {PadGlyph::Square, "DELETE"}, {V_BackButton(), "BACK"}};
        drawFooter(look, footer);
        return;
    }
    const std::string heading = "GALLERY";
    drawText(look, (SCREENWIDTH - textWidth(look, heading)) / 2, 6, heading, look.gold);
    if (!any) {
        drawText(look, 28, kListTop + kRowHeight * 2, "NO SCREENSHOTS YET", look.grey);
        drawText(look, 28, kListTop + kRowHeight * 4, "A SHORT PRESS OF THE SOUND BUTTON", nullptr);
        drawText(look, 28, kListTop + kRowHeight * 5, "TAKES ONE, IN A GAME OR HERE", nullptr);
    }
    makeThumb(look);
    const int columns = galleryColumns(), perPage = columns * 2;
    const int first = g.at / perPage * perPage;
    const int left = (SCREENWIDTH - (columns * (kThumbWidth + kGap) - kGap)) / 2;
    const auto frame = static_cast<std::uint8_t>(nearest(look.playpal, 90, 75, 65));
    for (int i = first; i < first + perPage && i < static_cast<int>(g.files.size()); ++i) {
        const int x = left + (i - first) % columns * (kThumbWidth + kGap);
        const int y = kListTop + 8 + (i - first) / columns * (kThumbHeight + kGap + 4);
        const bool chosen = i == g.at;
        const std::uint8_t edge = chosen ? look.whiteIndex : frame;
        for (int row = -2; row < kThumbHeight + 2; ++row)
            for (int col = -2; col < kThumbWidth + 2; ++col) {
                const bool border = row < 0 || col < 0 || row >= kThumbHeight || col >= kThumbWidth;
                if (border &&
                    (chosen || row == -1 || col == -1 || row == kThumbHeight || col == kThumbWidth))
                    screens[0][(y + row) * SCREENPITCH + x + col] = edge;
            }
        const auto thumb = g.thumbs.find(g.files[static_cast<std::size_t>(i)]);
        if (thumb == g.thumbs.end() || thumb->second.empty()) {
            const std::string says = thumb == g.thumbs.end() ? "..." : "?";
            drawText(look, x + (kThumbWidth - textWidth(look, says)) / 2, y + kThumbHeight / 2 - 4,
                     says, look.grey);
            continue;
        }
        for (int row = 0; row < kThumbHeight; ++row)
            std::memcpy(screens[0] + (y + row) * SCREENPITCH + x,
                        &thumb->second[static_cast<std::size_t>(row * kThumbWidth)], kThumbWidth);
    }
    const int pages = (static_cast<int>(g.files.size()) + perPage - 1) / perPage;
    if (pages > 1) {
        const std::string page =
            "PAGE " + std::to_string(g.at / perPage + 1) + " OF " + std::to_string(pages);
        drawText(look, SCREENWIDTH - 12 - textWidth(look, page), 6, page, look.grey);
    }
    footer.hints = {{V_ConfirmButton(), any ? "VIEW" : ""},
                    {PadGlyph::Square, any ? "DELETE" : ""},
                    {V_BackButton(), "BACK"}};
    drawFooter(look, footer);
}

// The palette index the frame is see-through at: the one whose colour has
// the nearest twin (drawn anywhere, it looks as its twin would).
auto Launcher::galleryKey(const Look& look) -> int
{
    static const Look* of = nullptr;
    static int key = 0;
    if (of == &look)
        return key;
    of = &look;
    long best = -1;
    const std::vector<std::uint8_t>& pal = look.playpal;
    for (int i = 0; i < 256; ++i)
        for (int j = 0; j < 256; ++j) {
            if (i == j)
                continue;
            const long dr = pal[i * 3] - pal[j * 3], dg = pal[i * 3 + 1] - pal[j * 3 + 1],
                       db = pal[i * 3 + 2] - pal[j * 3 + 2];
            const long d = dr * dr + dg * dg + db * db;
            if (best < 0 || d < best) {
                best = d;
                key = i;
            }
        }
    return key;
}

// Screen::Gallery's buttons.
auto Launcher::handleGallery(const Input& in) -> const CatalogEntry*
{
    Gallery& g = *gallery_;
    const int count = static_cast<int>(g.files.size());
    const int before = g.at;
    if (count) {
        const int across =
            in.down(platform::PadButton::Right) || in.down(platform::PadButton::RShoulder)  ? 1
            : in.down(platform::PadButton::Left) || in.down(platform::PadButton::LShoulder) ? -1
                                                                                            : 0;
        const int step = g.full ? across + in.upDown : across + in.upDown * galleryColumns();
        g.at = std::clamp(g.at + step, 0, count - 1);
    }
    if (g.at != before) {
        g.armed = -1;
        g.note.clear();
        sound("DSPSTOP");
    }
    if (in.down(in.cancel) || in.down(platform::PadButton::North)) {
        if (g.full) {
            g.full = false;
        } else {
            closeGallery();
            screen_ = Screen::Options;
        }
        return nullptr;
    }
    if (!count)
        return nullptr;
    if (in.down(in.confirm) && !g.full) {
        g.full = true;
        sound("DSPISTOL");
    } else if (in.down(platform::PadButton::West)) {
        g.note.clear();
        if (g.armed != g.at) {
            g.armed = g.at;
            return nullptr;
        }
        const std::string file = g.files[static_cast<std::size_t>(g.at)];
        const bool gone = platform::fileSystem().remove(g.folder + file);
        I_Printf("launcher: gallery: %s %s\n", file.c_str(), gone ? "deleted" : "NOT deleted");
        g.thumbs.erase(file);
        g.shownFile.clear();
        sound(gone ? "DSBAREXP" : "DSOOF");
        openGallery();
        if (!gone)
            g.note = "IT COULD NOT BE DELETED";
    }
    return nullptr;
}

// A screenshot taken meanwhile: in the gallery at once.
auto Launcher::galleryNews() -> void
{
    if (gallery_ && screen_ == Screen::Gallery) {
        const int at = gallery_->at;
        openGallery();
        gallery_->at = std::min(at, std::max(0, static_cast<int>(gallery_->files.size()) - 1));
    }
}

} // namespace engine::launcher
