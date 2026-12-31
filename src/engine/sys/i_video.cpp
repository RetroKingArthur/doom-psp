// SPDX-License-Identifier: GPL-2.0-or-later
//
// Video interface implemented over platform::Video.
//
// The renderer writes an 8-bit indexed image into screens[0]; presenting it
// (palette expansion, scaling) is entirely the backend's business.
//
#include "sys/i_video.h"
#include "render/r_quality.h"

#include "core/doomdef.h"
#include "core/doomstat.h"
#include "sys/i_system.h"
#include "render/r_main.h"
#include "render/r_renderer.h"
#include "render/v_video.h"

#include "platform/Platform.h"
#include "game/d_perf.h"
#include "game/m_settings.h"

#include <algorithm>
#include <cstring>

namespace engine {


namespace {

bool g_graphicsUp = false;
// A game's frames are shown (I_SetGameFrame): NATIVE's own size is theirs.
bool g_gameFrame = false;

// The frame's size: widescreen fills the display at Doom's pixel shape,
// NATIVE at the display's.
void setFrameSize(int width, int height, bool square)
{
    if (width == SCREENWIDTH && height == SCREENHEIGHT && square == SQUAREPIXELS)
        return;
    SQUAREPIXELS = square;
    SCREENWIDTH = width;
    SCREENPITCH = ScreenPitchFor(width);
    SCREENHEIGHT = height;
    WIDESCREENDELTA = (width - ORIGWIDTH) / 2;
    TALLSCREENDELTA = (height - ORIGHEIGHT) / 2;
    V_FitScreens();
    // The rows have a new length: what was drawn is gone.
    for (int i = 0; i < 4; ++i)
        if (screens[i])
            std::memset(screens[i], 0, V_ScreenBytes());
    if (g_graphicsUp && !platform::video().resize(SCREENWIDTH, SCREENHEIGHT, SCREENPITCH))
        I_Error("I_ApplyVideoOptions: cannot show a %dx%d frame", SCREENWIDTH, SCREENHEIGHT);
    // The view window, the border and the status bar follow on the next
    // frame.
    R_ApplyViewSettings();
}

} // namespace

namespace {
bool g_held = false;    // a frame is being drawn
bool g_pending = false; // and the options changed meanwhile
} // namespace

void I_HoldVideoOptions(bool hold)
{
    g_held = hold;
    if (!hold && g_pending) {
        g_pending = false;
        I_ApplyVideoOptions();
    }
}

void I_ApplyVideoOptions()
{
    if (g_held) {
        // (Its size changed under the view being drawn, the view drew past
        // the frame's rows: R_DrawColumn's crash on the PSP, SCREEN turned
        // quickly while a slow frame was drawn.)
        g_pending = true;
        return;
    }
    // The game's SCREEN and SMOOTHING, or the launcher's own (SETTINGS:
    // LAUNCHER): each its own, the one changed not the other.
    const Settings& set = M_Settings();
    const int mode = g_gameFrame ? set.video_keep_aspect : set.launcher_screen;
    platform::VideoOptions options;
    // 4:3 is shown pillarboxed; FULL stretches the classic frame and WIDE
    // fills the display with a wider one.
    options.keepAspect = mode == 1;
    options.smooth = (g_gameFrame ? set.video_smooth : set.launcher_smooth) != 0;
    // Frames come with the tics, 35 a second: not paced by the display.
    // FRAME RATE 60 draws them between the tics too, as often as the
    // display shows them: paced by it.
    options.vsync = set.video_interpolate != 0;
    platform::video().configure(options);
    // The launcher's NATIVE is the display's own frame: its size at the
    // largest whole-number scale that leaves NATIVE's room at least, the
    // backend showing it at that scale (its art that many pixels each:
    // sharp on any display). Its other SCREENs are the game's frames.
    // (AUTO's SMALLER: NATIVE's software view at WIDE's frame while slow.)
    if (!g_gameFrame && mode == kScreenNative) {
        int width = NATIVEWIDTH;
        int height = NATIVEHEIGHT;
        platform::video().displaySize(width, height);
        const int scale = std::max(1, std::min(width / NATIVEWIDTH, height / NATIVEHEIGHT));
        // (The frame no bigger than MAXSCREENWIDTH x MAXSCREENHEIGHT, NATIVE's
        // for now: a display with more room than a whole multiple of it, its
        // middle.)
        setFrameSize(std::clamp(width / scale, NATIVEWIDTH, MAXSCREENWIDTH),
                     std::clamp(height / scale, NATIVEHEIGHT, MAXSCREENHEIGHT), true);
    } else if (mode == kScreenNative && !R_Quality().smaller)
        setFrameSize(NATIVEWIDTH, NATIVEHEIGHT, true);
    else
        setFrameSize(mode == kScreenWide || mode == kScreenNative ? WIDESCREENWIDTH : ORIGWIDTH,
                     ORIGHEIGHT, false);
    // NATIVE's software view on a backend that shows it sharper than the
    // frame: drawn at its scale in a layer under the frame (render/r_draw);
    // the 2D in the frame as ever.
    const int scale = SQUAREPIXELS && !R_HardwareChosen()
                          ? std::clamp(platform::video().viewLayerScale(SCREENWIDTH, SCREENHEIGHT),
                                       1, MAXVIEWSCALE)
                          : 1;
    if (scale != VIEWSCALE) {
        VIEWSCALE = scale;
        R_ApplyViewSettings(); // (the view made again at it)
    }
    // GAMMA: the palette shown, made again through it (a copy: I_SetPalette
    // keeps what it is given in the same place).
    if (const byte* shown = I_ShownPalette()) {
        byte palette[256 * 3];
        std::memcpy(palette, shown, sizeof palette);
        I_SetPalette(palette);
    }
}

void I_ShowClassicPart(bool classic)
{
    // (NATIVE's frame only: another is shown whole.)
    classic = classic && SQUAREPIXELS;
    static bool shown = false;
    if (classic == shown)
        return;
    shown = classic;
    if (classic)
        platform::video().showPart(WIDESCREENDELTA, TALLSCREENDELTA, ORIGWIDTH, ORIGHEIGHT);
    else
        platform::video().showPart(0, 0, 0, 0);
}

void I_FitGameFrame()
{
    if (M_Settings().video_keep_aspect == kScreenNative)
        V_FitScreensFor(NATIVEWIDTH, NATIVEHEIGHT);
}

void I_SetGameFrame(bool game)
{
    I_ShowClassicPart(false);
    g_gameFrame = game;
    if (g_graphicsUp)
        I_ApplyVideoOptions();
}

bool I_GraphicsUp()
{
    return g_graphicsUp;
}

void I_InitGraphics()
{
    if (g_graphicsUp)
        return;

    I_ApplyVideoOptions();
    if (!platform::video().init(SCREENWIDTH, SCREENHEIGHT, SCREENPITCH))
        I_Error("I_InitGraphics: video initialisation failed");
    g_graphicsUp = true;
    // A GRAPHICS row changed, wherever it is shown: applied at once.
    M_ListenSettings(SettingGroup::Video, I_ApplyVideoOptions);
}

void I_ShutdownGraphics()
{
    platform::video().shutdown();
}

namespace {
byte g_shownPalette[256 * 3];
bool g_paletteShown = false;
} // namespace

const byte* I_ShownPalette()
{
    return g_paletteShown ? g_shownPalette : nullptr;
}

void I_SetPalette(const byte* palette)
{
    std::memcpy(g_shownPalette, palette, sizeof g_shownPalette);
    g_paletteShown = true;
    // Gamma correction is engine policy and applied here, so every backend
    // receives final display colours.
    platform::Rgb colors[256];
    const byte* gamma = gammatable[M_Settings().usegamma];
    for (auto& c : colors) {
        c.r = gamma[*palette++];
        c.g = gamma[*palette++];
        c.b = gamma[*palette++];
    }
    platform::video().setPalette(colors);
}

void I_UpdateNoBlit() {}

void I_FinishUpdate()
{
    {
        PerfScope perf(PerfSection::Present);
        const platform::PhaseScope phase(platform::Phase::Present);
        platform::video().present(screens[0]);
    }
    PERF_FrameDone();
}

void I_ReadScreen(byte* scr)
{
    std::memcpy(scr, screens[0], static_cast<std::size_t>(SCREENPITCH) * SCREENHEIGHT);
}

} // namespace engine
