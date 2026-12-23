// SPDX-License-Identifier: GPL-2.0-or-later
#include "ui/hud_layout.h"

#include "core/doomdef.h"
#include "game/m_settings.h"
#include "render/v_video.h"
#include "ui/am_map.h"
#include "ui/st_sbardef.h"
#include "ui/st_stuff.h"

namespace engine {

namespace {

constexpr int kMargin = 4;       // from the frame's edges
constexpr int kMessageRows = 12; // Doom's message line at the frame's top, and room under it

bool wadsChosen()
{
    const Settings& set = M_Settings();
    return set.screenblocks == kHudFullScreen && set.hud_style == kHudWads;
}

} // namespace

HudKind HUD_Kind()
{
    const Settings& set = M_Settings();
    if (set.screenblocks != kHudFullScreen)
        return HudKind::StatusBar;
    switch (set.hud_style) {
    case kHudLine:
        return HudKind::Line;
    case kHudNone:
        return HudKind::None;
    case kHudWads:
        return SB_HasFullscreen() ? HudKind::Wads : HudKind::Corners;
    default:
        return HudKind::Corners;
    }
}

std::vector<HudKind> HUD_Choices()
{
    std::vector<HudKind> choices{HudKind::StatusBar, HudKind::Corners, HudKind::Line,
                                 HudKind::None};
    if (SB_HasFullscreen() || wadsChosen())
        choices.push_back(HudKind::Wads);
    return choices;
}

void HUD_Choose(HudKind kind)
{
    Settings& set = M_EditSettings();
    set.screenblocks = kind == HudKind::StatusBar ? kHudStatusBar : kHudFullScreen;
    switch (kind) {
    case HudKind::Corners:
        set.hud_style = kHudCorners;
        break;
    case HudKind::Line:
        set.hud_style = kHudLine;
        break;
    case HudKind::None:
        set.hud_style = kHudNone;
        break;
    case HudKind::Wads:
        set.hud_style = kHudWads;
        break;
    case HudKind::StatusBar:
        break; // (the style kept for the whole screen's next time)
    }
}

bool HUD_IsOurs(HudKind kind)
{
    return kind == HudKind::Corners || kind == HudKind::Line;
}

HudPlaces HUD_Places()
{
    HudPlaces p;
    p.width = SCREENWIDTH;
    p.height = SCREENHEIGHT;
    p.margin = kMargin;
    p.classicBottomTop = V_ClassicBottomTop();
    p.underMessages = kMessageRows;
    // (The automap shows the status bar whatever the HUD.)
    const HudKind kind = AM_Active() ? HudKind::StatusBar : HUD_Kind();
    switch (kind) {
    case HudKind::StatusBar:
        p.dataTop = SCREENHEIGHT - ST_HEIGHT;
        break;
    case HudKind::Corners:
    case HudKind::Line:
        p.dataTop = SCREENHEIGHT - ST_FullscreenHudRows();
        break;
    case HudKind::Wads:
        p.dataTop = p.classicBottomTop + ST_Y; // (a WAD's HUD in the status bar's rows)
        break;
    case HudKind::None:
        p.dataTop = SCREENHEIGHT - kMargin;
        break;
    }
    return p;
}

} // namespace engine
