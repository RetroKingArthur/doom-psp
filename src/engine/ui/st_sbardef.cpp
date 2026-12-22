// SPDX-License-Identifier: GPL-2.0-or-later
//
// ID24's SBARDEF: see st_sbardef.h. As Woof draws them (its own
// extensions, such as widgets and minimaps, left out).

#include "ui/st_sbardef.h"
#include "core/per_game.h"

#include "core/d_items.h"
#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/info.h"
#include "core/m_json.h"
#include "core/m_swap.h"
#include "core/z_zone.h"
#include "game/d_deh.h"
#include "game/g_session.h"
#include "play/d_player.h"
#include "render/r_boom.h"
#include "render/r_defs.h"
#include "render/v_video.h"
#include "sys/i_system.h"
#include "ui/st_stuff.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace engine {

namespace {

enum Condition : int
{
    kWeaponOwned,
    kWeaponSelected,
    kWeaponNotSelected,
    kWeaponHasAmmo,
    kSelectedWeaponHasAmmo,
    kSelectedWeaponAmmoType,
    kWeaponSlotOwned,
    kWeaponSlotNotOwned,
    kWeaponSlotSelected,
    kWeaponSlotNotSelected,
    kItemOwned,
    kItemNotOwned,
    kFeatureLevelGreaterEqual,
    kFeatureLevelLess,
    kSessionTypeEqual,
    kSessionTypeNotEqual,
    kModeEqual,
    kModeNotEqual,
    kHudModeEqual,
};

enum NumberType : int
{
    kHealth,
    kArmor,
    kFrags,
    kAmmo,
    kAmmoSelected,
    kMaxAmmo,
    kWeaponAmmo,
    kWeaponMaxAmmo,
};

enum ElementType : int
{
    kCanvas,
    kGraphic,
    kAnimation,
    kFace,
    kFaceBackground,
    kNumber,
    kPercent
};

// Alignment bits.
constexpr int kHMiddle = 0x01;
constexpr int kHRight = 0x02;
constexpr int kVMiddle = 0x04;
constexpr int kVBottom = 0x08;
constexpr int kIgnoreXOffset = 0x10;
constexpr int kIgnoreYOffset = 0x20;

// Number font types.
enum FontType : int
{
    kMono0,
    kMonoMax,
    kProportional
};

struct NumberFont
{
    std::string name;
    int type = kMono0;
    int monowidth = 0;
    int maxheight = 0;
    patch_t* numbers[10] = {};
    patch_t* percent = nullptr;
    patch_t* minus = nullptr;
};

// The part of a graphic drawn (Woof's crop): from `left`/`top` (from its
// middle with `center`), `width` by `height` (0: all).
struct Crop
{
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    bool center = false;
};

// How an element's graphics are drawn.
struct Style
{
    const byte* translation = nullptr;
    const byte* tranmap = nullptr;
    const Crop* crop = nullptr;
};

struct ConditionDef
{
    int condition = 0;
    int param = 0;
};

struct Frame
{
    patch_t* patch = nullptr;
    int tics = 1;
};

struct Element
{
    int type = kCanvas;
    int x = 0;
    int y = 0;
    int alignment = 0;
    std::vector<ConditionDef> conditions;
    std::vector<Element> children;
    // by type
    patch_t* patch = nullptr;  // graphic
    std::vector<Frame> frames; // animation
    std::size_t frame = 0;
    int ticsLeft = 0;
    const NumberFont* font = nullptr; // number, percent
    int numberType = 0;
    int param = 0;
    int maxlength = 0;
    // canvas: its extent (from its children)
    int width = 0;
    int height = 0;
    // How its graphics are drawn.
    const byte* translation = nullptr; // a colour remap lump (256 entries)
    int tranmap = -2;                  // translucency: -2 none, -1 Boom's, else a lump
    Crop crop;                         // graphics and faces
};

struct StatusBar
{
    int height = 32;
    bool fullscreen = false;
    std::string fillflat;
    std::vector<Element> children;
};

std::vector<NumberFont> g_fonts;
std::vector<StatusBar> g_bars;
bool g_active = false;

patch_t* patchNamed(const std::string& name)
{
    int lump = W_CheckNumForNameIn(name.c_str(), kNsGlobal);
    if (lump < 0)
        lump = W_CheckNumForName(name.c_str());
    if (lump < 0) {
        // The combined keys (a card and a skull of one colour: STKEYS6 to
        // 8) come with the re-release's program, not its WADs: the skull
        // is shown, as the classic bar shows it.
        if (name.size() == 7 && name.compare(0, 6, "STKEYS") == 0 && name[6] >= '6' &&
            name[6] <= '8')
            return patchNamed("STKEYS" + std::string(1, static_cast<char>(name[6] - 3)));
        I_Printf("SBARDEF: no graphic %s\n", name.c_str());
        return nullptr;
    }
    return W_CacheLumpNumAs<patch_t>(lump, PU_STATIC);
}

bool readElement(const JsonValue& json, Element& out);

bool readElementOf(const JsonValue& json, int type, Element& out)
{
    out.type = type;
    out.x = static_cast<int>(json.numberOr("x", 0));
    out.y = static_cast<int>(json.numberOr("y", 0));
    out.alignment = static_cast<int>(json.numberOr("alignment", 0));
    if (json["translucency"].boolean)
        out.tranmap = -1;
    if (const std::string name = json.stringOr("tranmap"); !name.empty()) {
        const int lump = W_CheckNumForName(name.c_str());
        if (lump >= 0 && W_LumpLength(lump) >= 256 * 256)
            out.tranmap = lump;
    }
    if (const std::string name = json.stringOr("translation"); !name.empty()) {
        // A colour remap lump, as ID24's things use (other ports' own
        // colour names are not followed).
        const int lump = W_CheckNumForName(name.c_str());
        if (lump >= 0 && W_LumpLength(lump) >= 256)
            out.translation = W_CacheLumpNumAs<byte>(lump, PU_STATIC);
    }
    if (const JsonValue& crop = json["crop"]; crop.isObject()) {
        out.crop.left = static_cast<int>(crop.numberOr("left", 0));
        out.crop.top = static_cast<int>(crop.numberOr("top", 0));
        out.crop.width = static_cast<int>(crop.numberOr("width", 0));
        out.crop.height = static_cast<int>(crop.numberOr("height", 0));
        out.crop.center = crop["center"].boolean;
    }
    for (const JsonValue& c : json["conditions"].array)
        out.conditions.push_back({static_cast<int>(c.numberOr("condition", -1)),
                                  static_cast<int>(c.numberOr("param", 0))});
    for (const JsonValue& c : json["children"].array) {
        Element child;
        if (readElement(c, child))
            out.children.push_back(std::move(child));
    }
    switch (type) {
    case kGraphic:
        out.patch = patchNamed(json.stringOr("patch"));
        return out.patch != nullptr;
    case kAnimation:
        for (const JsonValue& f : json["frames"].array) {
            Frame frame;
            frame.patch = patchNamed(f.stringOr("lump"));
            frame.tics = std::max(1, static_cast<int>(f.numberOr("duration", 0) * TICRATE));
            out.frames.push_back(frame);
        }
        return !out.frames.empty();
    case kNumber:
    case kPercent: {
        const std::string fontName = json.stringOr("font");
        for (const NumberFont& f : g_fonts)
            if (f.name == fontName)
                out.font = &f;
        out.numberType = static_cast<int>(json.numberOr("type", 0));
        out.param = static_cast<int>(json.numberOr("param", 0));
        out.maxlength = static_cast<int>(json.numberOr("maxlength", 3));
        return out.font != nullptr;
    }
    default:
        return true;
    }
}

bool readElement(const JsonValue& json, Element& out)
{
    static const char* const kNames[] = {"canvas",         "graphic", "animation", "face",
                                         "facebackground", "number",  "percent"};
    for (int type = 0; type < static_cast<int>(std::size(kNames)); ++type)
        if (json[kNames[type]].isObject())
            return readElementOf(json[kNames[type]], type, out);
    return false; // (another port's own element)
}

bool readFont(const JsonValue& json, NumberFont& out)
{
    out.name = json.stringOr("name");
    const std::string stem = json.stringOr("stem");
    out.type = static_cast<int>(json.numberOr("type", 0));
    if (out.name.empty() || stem.empty())
        return false;
    int maxwidth = 0;
    auto load = [&stem](const char* suffix) -> patch_t* {
        const std::string name = stem + suffix;
        const int lump = W_CheckNumForName(name.c_str());
        return lump >= 0 ? W_CacheLumpNumAs<patch_t>(lump, PU_STATIC) : nullptr;
    };
    for (int n = 0; n < 10; ++n) {
        const std::string suffix = "NUM" + std::to_string(n);
        out.numbers[n] = load(suffix.c_str());
        if (!out.numbers[n]) {
            I_Printf("SBARDEF: font %s has no %s%s\n", out.name.c_str(), stem.c_str(),
                     suffix.c_str());
            return false;
        }
        maxwidth = std::max<int>(maxwidth, SHORT(out.numbers[n]->width));
        out.maxheight = std::max<int>(out.maxheight, SHORT(out.numbers[n]->height));
    }
    out.minus = load("MINUS");
    out.percent = load("PRCNT");
    if (out.minus)
        maxwidth = std::max<int>(maxwidth, SHORT(out.minus->width));
    if (out.percent)
        maxwidth = std::max<int>(maxwidth, SHORT(out.percent->width));
    out.monowidth = out.type == kMono0 ? SHORT(out.numbers[0]->width) : maxwidth;
    return true;
}

// The weapon slot a weapon is on (ID24's; the original games' keys).
int slotOf(int weapon)
{
    static const int kSlots[NUMWEAPONS] = {1, 2, 3, 4, 5, 6, 7, 1, 3};
    return weapon >= 0 && weapon < NUMWEAPONS ? kSlots[weapon] : 0;
}

// ID24's item types (the generic pickups'), owned.
bool itemOwned(const player_t* p, int item)
{
    switch (item) {
    case PICKUP_BLUEKEY:
    case PICKUP_YELLOWKEY:
    case PICKUP_REDKEY:
    case PICKUP_BLUESKULL:
    case PICKUP_YELLOWSKULL:
    case PICKUP_REDSKULL:
        return p->cards[item - PICKUP_BLUEKEY];
    case PICKUP_BACKPACK:
        return p->backpack;
    case PICKUP_GREENARMOR:
    case PICKUP_BLUEARMOR:
        return p->armortype == item - PICKUP_GREENARMOR + 1;
    case PICKUP_AREAMAP:
        return p->powers[pw_allmap] != 0;
    case PICKUP_LITEAMP:
        return p->powers[pw_infrared] != 0;
    case PICKUP_BERSERK:
        return p->powers[pw_strength] != 0;
    case PICKUP_BLURSPHERE:
        return p->powers[pw_invisibility] != 0;
    case PICKUP_RADSUIT:
        return p->powers[pw_ironfeet] != 0;
    case PICKUP_INVULNSPHERE:
        return p->powers[pw_invulnerability] || (p->cheats & CF_GODMODE);
    default:
        return false;
    }
}

bool holds(const std::vector<ConditionDef>& conditions, const player_t* p)
{
    const int session = G_Session().netgame ? std::min(G_Session().deathmatch + 1, 2) : 0;
    // GAMECONF's modes: registered (shareware too), retail, commercial.
    const int mode = D_Game().gamemode == retail ? 1 : D_Game().gamemode == commercial ? 2 : 0;
    // Feature levels go up to ID24's; this game is at MBF21's (7) and
    // some of ID24's.
    constexpr int kFeatureLevel = 7;
    const int ready = p->readyweapon;
    for (const ConditionDef& c : conditions) {
        bool ok = true;
        switch (c.condition) {
        case kWeaponOwned:
            ok = c.param >= 0 && c.param < NUMWEAPONS && p->weaponowned[c.param];
            break;
        case kWeaponSelected:
            ok = ready == c.param;
            break;
        case kWeaponNotSelected:
            ok = ready != c.param;
            break;
        case kWeaponHasAmmo:
            ok = c.param >= 0 && c.param < NUMWEAPONS && weaponinfo[c.param].ammo != am_noammo;
            break;
        case kSelectedWeaponHasAmmo:
            ok = weaponinfo[ready].ammo != am_noammo;
            break;
        case kSelectedWeaponAmmoType:
            ok = weaponinfo[ready].ammo == c.param;
            break;
        case kWeaponSlotOwned:
        case kWeaponSlotNotOwned: {
            bool owned = false;
            for (int w = 0; w < NUMWEAPONS; ++w)
                owned = owned || (slotOf(w) == c.param && p->weaponowned[w]);
            ok = (c.condition == kWeaponSlotOwned) == owned;
            break;
        }
        case kWeaponSlotSelected:
            ok = slotOf(ready) == c.param;
            break;
        case kWeaponSlotNotSelected:
            ok = slotOf(ready) != c.param;
            break;
        case kItemOwned:
            ok = itemOwned(p, c.param);
            break;
        case kItemNotOwned:
            ok = !itemOwned(p, c.param);
            break;
        case kFeatureLevelGreaterEqual:
            ok = kFeatureLevel >= c.param;
            break;
        case kFeatureLevelLess:
            ok = kFeatureLevel < c.param;
            break;
        case kSessionTypeEqual:
            ok = session == c.param;
            break;
        case kSessionTypeNotEqual:
            ok = session != c.param;
            break;
        case kModeEqual:
            ok = mode == c.param;
            break;
        case kModeNotEqual:
            ok = mode != c.param;
            break;
        case kHudModeEqual:
            ok = c.param == 0; // (no compact HUD here)
            break;
        default:
            break; // (another port's own: ignored, as Woof does its unknown ones)
        }
        if (!ok)
            return false;
    }
    return true;
}

int numberOf(const Element& e, const player_t* p)
{
    switch (e.numberType) {
    case kHealth:
        return p->health;
    case kArmor:
        return p->armorpoints;
    case kFrags: {
        int frags = 0;
        for (int i = 0; i < MAXPLAYERS; ++i)
            frags += &players[i] == p ? -p->frags[i] : p->frags[i];
        return frags;
    }
    case kAmmo:
        return e.param >= 0 && e.param < NUMAMMO ? p->ammo[e.param] : 0;
    case kAmmoSelected:
        return weaponinfo[p->readyweapon].ammo < NUMAMMO ? p->ammo[weaponinfo[p->readyweapon].ammo]
                                                         : 0;
    case kMaxAmmo:
        return e.param >= 0 && e.param < NUMAMMO ? p->maxammo[e.param] : 0;
    case kWeaponAmmo:
    case kWeaponMaxAmmo: {
        if (e.param < 0 || e.param >= NUMWEAPONS || weaponinfo[e.param].ammo >= NUMAMMO)
            return 0;
        const int ammo = weaponinfo[e.param].ammo;
        return e.numberType == kWeaponAmmo ? p->ammo[ammo] : p->maxammo[ammo];
    }
    default:
        return 0;
    }
}

// Draws a patch with its corner (or middle, or other side) at (x, y),
// unless it would reach off the screen; extends the box (x2, y2) by it.
// Draws the columns [firstColumn, firstColumn + width) and rows [firstRow,
// firstRow + height) of `patch` with that part's corner at (left, top),
// clipped to the screen, through the style's translation and translucency.
void blitPatch(int left, int top, const patch_t* patch, int firstColumn, int width, int firstRow,
               int height, const Style& style)
{
    // The hardware renderer's reserved indices (its key, where the scene
    // shows through) are kept out of the frame; nothing can be blended with
    // the scene, so a translucent graphic is opaque over it.
    const byte* remap = V_PatchRemap();
    const byte* translation = style.translation;
    const byte* tranmap = style.tranmap;
    // The bar's coordinates are the classic screen's, centred in the frame.
    left += WIDESCREENDELTA;
    // (Each run of a post clipped to the rows drawn and to the screen first,
    // then copied without a test a pixel: drawn every frame, the test a pixel
    // was most of the time the PSP spent on 2D.)
    const int rowStart = std::max(0, -top);                  // r from this
    const int rowEnd = std::min(height, SCREENHEIGHT - top); // to this
    for (int c = std::max(0, -left); c < width && left + c < SCREENWIDTH; ++c) {
        const column_t* column = patch->column(firstColumn + c);
        byte* const columnTop = screens[0] + left + c;
        int row = -1; // tall patches (DeePsea): a topdelta at or below the last adds to it
        for (; !column->isEnd(); column = column->next()) {
            row = column->topdelta <= row ? row + column->topdelta : column->topdelta;
            // Pixel k of the run: r = base + k, at y = top + r.
            const int base = row - firstRow;
            const int k0 = std::max(0, rowStart - base);
            const int k1 = std::min(static_cast<int>(column->length), rowEnd - base);
            if (k0 >= k1)
                continue;
            const byte* source = column->pixels() + k0;
            byte* dest = columnTop + (top + base + k0) * SCREENPITCH;
            const int count = k1 - k0;
            if (!translation && !tranmap) {
                for (int k = 0; k < count; ++k, dest += SCREENPITCH)
                    *dest = remap[source[k]];
                continue;
            }
            for (int k = 0; k < count; ++k, dest += SCREENPITCH) {
                byte colour = translation ? translation[source[k]] : source[k];
                if (tranmap && remap[*dest] == *dest)
                    colour = tranmap[*dest * 256 + colour];
                *dest = remap[colour];
            }
        }
    }
    V_MarkRect(std::max(0, left), std::max(0, top), std::min(width, SCREENWIDTH),
               std::min(height, SCREENHEIGHT));
}

// Draws a patch with its corner (or middle, or other side) at (x, y),
// clipped to the screen; extends the box (x2, y2) by it.
void drawPatch(int x, int y, int alignment, patch_t* patch, int maxheight, bool dry, int* x2,
               int* y2, const Style& style = {})
{
    if (!patch)
        return;
    const int patchWidth = SHORT(patch->width);
    const int patchHeight = SHORT(patch->height);
    // Woof's crop.
    const Crop crop = style.crop ? *style.crop : Crop{};
    const int firstColumn =
        std::clamp(crop.center ? patchWidth / 2 + crop.left : crop.left, 0, patchWidth);
    const int firstRow =
        std::clamp(crop.center ? patchHeight / 2 + crop.top : crop.top, 0, patchHeight);
    const int width = std::min(crop.width ? crop.width : patchWidth, patchWidth - firstColumn);
    const int drawnHeight =
        std::min(crop.height ? crop.height : patchHeight, patchHeight - firstRow);
    const int height = maxheight ? maxheight : drawnHeight;
    const int xoffset = (alignment & kIgnoreXOffset) ? 0 : SHORT(patch->leftoffset);
    const int yoffset = (alignment & kIgnoreYOffset) ? 0 : SHORT(patch->topoffset);
    if (alignment & kHMiddle)
        x = x - width / 2 + xoffset;
    else if (alignment & kHRight)
        x -= width;
    if (alignment & kVMiddle)
        y = y - height / 2 + yoffset;
    else if (alignment & kVBottom)
        y -= height;
    if (x2)
        *x2 = std::max(*x2, x + width);
    if (y2)
        *y2 = std::max(*y2, y + height);
    if (dry || width <= 0 || drawnHeight <= 0)
        return;
    // Its top-left corner lands at (x - xoffset, y - yoffset).
    blitPatch(x - xoffset, y - yoffset, patch, firstColumn, width, firstRow, drawnHeight, style);
}

// An element's style (`cropped`: its crop applies, as to graphics and faces).
Style styleOf(const Element& e, bool cropped)
{
    Style style;
    style.translation = e.translation;
    style.tranmap = e.tranmap != -2 ? R_TranMap(e.tranmap) : nullptr;
    style.crop = cropped ? &e.crop : nullptr;
    return style;
}

void drawNumber(int x, int y, const Element& e, const player_t* p, bool dry, int* x2, int* y2)
{
    const NumberFont& font = *e.font;
    int value = numberOf(e, p);
    const int power = value < 0 ? e.maxlength - 1 : e.maxlength;
    const int max = static_cast<int>(std::lround(std::pow(10.0, power))) - 1;
    int digits;
    int glyphs;
    if (value < 0 && font.minus) {
        value = std::max(-max, value);
        digits = static_cast<int>(std::log10(-value)) + 1;
        glyphs = digits + 1;
    } else {
        value = std::clamp(value, 0, max);
        digits = glyphs = value ? static_cast<int>(std::log10(value)) + 1 : 1;
    }
    const bool percent = e.type == kPercent && font.percent;
    if (percent)
        ++glyphs;
    int total = font.monowidth * glyphs;
    if (font.type == kMono0 && percent)
        total += std::max(0, SHORT(font.percent->width) - font.monowidth);
    else if (font.type == kProportional) {
        total = 0;
        if (value < 0 && font.minus)
            total += SHORT(font.minus->width);
        for (int v = std::abs(value); v > 0; v /= 10)
            total += SHORT(font.numbers[v % 10]->width);
        if (value == 0)
            total += SHORT(font.numbers[0]->width);
        if (percent)
            total += SHORT(font.percent->width);
    }
    int xoffset = 0;
    if (e.alignment & kHMiddle)
        xoffset -= total >> 1;
    else if (e.alignment & kHRight)
        xoffset -= total;

    auto glyph = [&](patch_t* g) {
        int width;
        int diff;
        if (font.type == kProportional) {
            width = g ? SHORT(g->width) : 4;
            diff = 0;
        } else {
            width = font.monowidth;
            diff = (g ? SHORT(g->width) : 4) - width;
        }
        if (e.alignment & kHMiddle)
            xoffset += (width + diff) >> 1;
        else if (e.alignment & kHRight)
            xoffset += width + diff;
        drawPatch(x + xoffset, y, e.alignment, g, font.maxheight, dry, x2, y2, styleOf(e, false));
        if (e.alignment & kHMiddle)
            xoffset += width - ((width - diff) >> 1);
        else if (e.alignment & kHRight)
            xoffset -= diff;
        else
            xoffset += width;
    };
    if (value < 0 && font.minus) {
        glyph(font.minus);
        value = -value;
    }
    for (int i = digits - 1; i >= 0; --i) {
        const int base = static_cast<int>(std::lround(std::pow(10.0, i)));
        glyph(font.numbers[(value / base) % 10]);
    }
    if (percent)
        glyph(font.percent);
}

void drawElement(int x, int y, Element& e, const player_t* p, bool dry, int* x2, int* y2);

// A canvas's size: where its children reach (they are drawn dry).
void measureCanvas(Element& e, const player_t* p)
{
    int width = 0;
    int height = 0;
    for (Element& child : e.children) {
        if (!holds(child.conditions, p))
            continue;
        int cw = child.x;
        int ch = child.y;
        const int alignment = child.alignment;
        child.alignment &= ~(kHMiddle | kHRight | kVMiddle | kVBottom);
        drawElement(0, 0, child, p, true, &cw, &ch);
        child.alignment = alignment;
        width = std::max(width, cw);
        height = std::max(height, ch);
    }
    e.width = width;
    e.height = height;
}

void drawElement(int x, int y, Element& e, const player_t* p, bool dry, int* x2, int* y2)
{
    if (!holds(e.conditions, p))
        return;
    x += e.x;
    y += e.y;
    switch (e.type) {
    case kCanvas:
        measureCanvas(e, p);
        if (e.alignment & kHMiddle)
            x -= e.width / 2;
        else if (e.alignment & kHRight)
            x -= e.width;
        if (e.alignment & kVMiddle)
            y -= e.height / 2;
        else if (e.alignment & kVBottom)
            y -= e.height;
        break;
    case kGraphic:
        drawPatch(x, y, e.alignment, e.patch, 0, dry, x2, y2, styleOf(e, true));
        break;
    case kAnimation:
        drawPatch(x, y, e.alignment, e.frames[e.frame].patch, 0, dry, x2, y2, styleOf(e, false));
        break;
    case kFace:
        drawPatch(x, y, e.alignment, ST_FacePatch(), 0, dry, x2, y2, styleOf(e, true));
        break;
    case kFaceBackground:
        drawPatch(x, y, e.alignment, ST_FaceBackPatch(), 0, dry, x2, y2, styleOf(e, true));
        break;
    case kNumber:
    case kPercent:
        drawNumber(x, y, e, p, dry, x2, y2);
        break;
    default:
        break;
    }
    for (Element& child : e.children)
        drawElement(x, y, child, p, dry, x2, y2);
}

void tickElement(Element& e)
{
    if (e.type == kAnimation && --e.ticsLeft <= 0) {
        e.frame = (e.frame + 1) % e.frames.size();
        e.ticsLeft = e.frames[e.frame].tics;
    }
    for (Element& child : e.children)
        tickElement(child);
}

void drawBar(StatusBar& bar, const player_t* p)
{
    // (A full-screen bar's coordinates are the classic screen's, its bottom
    // the frame's: in NATIVE's taller frame, its HUD at the bottom too.)
    const int top = bar.fullscreen ? V_ClassicBottomTop() : SCREENHEIGHT - bar.height;
    if (!bar.fullscreen) {
        // Behind the bar: its flat, or the view border's.
        const std::string flatName = !bar.fillflat.empty()             ? bar.fillflat
                                     : D_Game().gamemode == commercial ? "GRNROCK"
                                                                       : "FLOOR7_2";
        const int lump = W_CheckNumForNameIn(flatName.c_str(), kNsFlats);
        if (lump >= 0 && W_LumpLength(lump) >= 64 * 64) {
            const byte* flat = W_CacheLumpNumAs<byte>(lump, PU_CACHE);
            for (int y = top; y < SCREENHEIGHT; ++y) {
                // (A row of the flat at a time: it repeats every 64 pixels.)
                const byte* row = flat + ((y & 63) << 6);
                byte* dest = screens[0] + y * SCREENPITCH;
                for (int x = 0; x < SCREENWIDTH; x += 64)
                    std::memcpy(dest + x, row,
                                static_cast<std::size_t>(std::min(64, SCREENWIDTH - x)));
            }
        }
    }
    for (Element& e : bar.children)
        drawElement(0, top, e, p, false, nullptr, nullptr);
}

} // namespace

bool SB_Load()
{
    g_fonts.clear();
    g_bars.clear();
    g_active = false;
    const int lump = W_CheckNumForName("SBARDEF");
    if (lump < 0)
        return false;
    std::vector<char> text(static_cast<std::size_t>(W_LumpLength(lump)));
    W_ReadLump(lump, text.data());
    JsonValue root;
    std::string error;
    if (!M_ParseJson(text.data(), text.size(), root, error) ||
        root.stringOr("type") != "statusbar") {
        I_Printf("SBARDEF: not a status bar definition %s\n", error.c_str());
        return false;
    }
    const JsonValue& data = root["data"];
    // (Fonts first: numbers point at them; the vector stays as it is.)
    g_fonts.reserve(data["numberfonts"].array.size());
    for (const JsonValue& f : data["numberfonts"].array) {
        NumberFont font;
        if (readFont(f, font))
            g_fonts.push_back(std::move(font));
    }
    for (const JsonValue& b : data["statusbars"].array) {
        StatusBar bar;
        bar.height = static_cast<int>(b.numberOr("height", 32));
        bar.fullscreen = b["fullscreenrender"].boolean;
        bar.fillflat = b.stringOr("fillflat");
        for (const JsonValue& c : b["children"].array) {
            Element e;
            if (readElement(c, e))
                bar.children.push_back(std::move(e));
        }
        g_bars.push_back(std::move(bar));
    }
    g_active = !g_bars.empty();
    I_Printf("SBARDEF: %zu status bars, %zu number fonts\n", g_bars.size(), g_fonts.size());
    return g_active;
}

bool SB_Active()
{
    return g_active;
}

void SB_Ticker()
{
    for (StatusBar& bar : g_bars)
        for (Element& e : bar.children)
            tickElement(e);
}

bool SB_DrawStatusBar(const player_t* player)
{
    if (!g_active || g_bars.empty() || g_bars[0].fullscreen)
        return false;
    drawBar(g_bars[0], player);
    return true;
}

bool SB_DrawFullscreen(const player_t* player)
{
    if (!g_active)
        return false;
    for (std::size_t i = 1; i < g_bars.size(); ++i)
        if (g_bars[i].fullscreen) {
            drawBar(g_bars[i], player);
            return true;
        }
    return false;
}

bool SB_HasFullscreen()
{
    return g_active && std::any_of(g_bars.begin() + std::min<std::size_t>(1, g_bars.size()),
                                   g_bars.end(), [](const StatusBar& b) { return b.fullscreen; });
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_bars, g_fonts, g_active);

} // namespace engine
