// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/hw/hw_scene.h"
#include "render/r_quality.h"
#include "core/per_game.h"

#include "render/hw/hw_geometry.h"
#include "render/hw/hw_images.h"
#include "render/hw/hw_key.h"
#include "render/hw/hw_sky.h"
#include "core/doomstat.h"
#include "core/m_bbox.h"
#include "core/z_zone.h"
#include "game/d_perf.h"
#include "play/p_local.h"
#include "play/p_play.h"
#include "render/r_boom.h"
#include "render/r_draw.h"
#include "render/r_internal.h"
#include "render/r_interp.h"
#include "wad/w_wad.h"
#include "play/p_rules.h"

#include <array>
#include <cassert>
#include <climits>
#include <cstddef>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <vector>

namespace engine::hw {

Frame g_frame;

namespace {

// Receives the scene in NoDraw mode.
class NullRenderer3D final : public platform::Renderer3D
{
public:
    void beginScene(const platform::Camera3D&, int) override {}
    void setRemap(const std::uint8_t*) override {}
    void drawBackground(const Texture3D&, const platform::BackgroundStop*, int, float, float, bool,
                        int) override
    {}
    void drawPolygon(const Texture3D&, Blend3D, const Vertex3D*, int) override {}
    void endScene() override {}
    void textureWritten(const Texture3D&, bool) override {}
};
NullRenderer3D g_nullRenderer;

// PlainFloors: one flat colour.
alignas(64) byte g_plainPixels[16 * 16];
bool g_plainWritten = false;

// The palette remap drawing with a colormap other than the usual one (an
// ID24 tint, Boom's 242 for the view): its brightest row. (The hardware
// darkens by the vertex colours, so a tint's darker rows are only
// approximated: dark colours stay dark, without the tint's own shading.)
// The fixed colormap (light amp, invulnerability) comes first.
const byte* colormapRemap(const lighttable_t* colormap)
{
    if (g_frame.fixedRemap)
        return g_frame.fixedRemap;
    return colormap == R_Data().colormaps ? nullptr : colormap;
}

// The colour a colormap fades to as it darkens (0xBBGGRR; 0 when it fades
// to black, as Doom's own does). Fog and water colormaps fade to a colour:
// the hardware darkens by the vertex colours, so a second pass adds this
// colour in proportion to the darkness (Blend3D::Fog), which a colormap
// made by fading each colour towards it matches.
std::uint32_t fadeColor(const lighttable_t* colormap)
{
    if (!colormap || colormap == R_Data().colormaps)
        return 0;
    static std::unordered_map<const lighttable_t*, std::uint32_t> fades;
    PER_GAME(fades);
    const auto found = fades.find(colormap);
    if (found != fades.end())
        return found->second;
    const auto* pal = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    // The darkest row's average colour.
    int sum[3] = {};
    for (int i = 0; i < 256; ++i)
        for (int c = 0; c < 3; ++c)
            sum[c] += pal[colormap[(NUMCOLORMAPS - 1) * 256 + i] * 3 + c];
    const std::uint32_t r = sum[0] / 256;
    const std::uint32_t g = sum[1] / 256;
    const std::uint32_t b = sum[2] / 256;
    // Nearly black: the vertex colours alone are right.
    const std::uint32_t fade = r + g + b < 24 ? 0 : (b << 16 | g << 8 | r);
    fades.emplace(colormap, fade);
    return fade;
}

// The fog pass's colour at a vertex lit `color` (grey): the fade colour,
// as much as the vertex is dark.
std::uint32_t fogColor(std::uint32_t fade, std::uint32_t color)
{
    const std::uint32_t dark = 255 - (color & 0xff);
    const std::uint32_t r = (fade & 0xff) * dark / 255;
    const std::uint32_t g = (fade >> 8 & 0xff) * dark / 255;
    const std::uint32_t b = (fade >> 16 & 0xff) * dark / 255;
    return 0xff000000u | b << 16 | g << 8 | r;
}

// Draws the fog pass over a polygon just drawn, opaque or masked (see
// fadeColor).
void drawFog(std::uint32_t fade, const Texture3D& texture, const Vertex3D* vertices, int count)
{
    const platform::PhaseScope phase(platform::Phase::Fog);
    Vertex3D fogged[kMaxPolygonVertices];
    for (int i = 0; i < count; ++i) {
        fogged[i] = vertices[i];
        fogged[i].color = fogColor(fade, vertices[i].color);
    }
    g_frame.renderer->drawPolygon(texture, Blend3D::Fog, fogged, count);
}

// Remaps combining a player translation with a colormap's, for this
// frame (kept until the scene is drawn: deferred sprites use them).
struct CombinedRemap
{
    const byte* colormap;
    const byte* translation;
    byte table[256];
};
std::deque<CombinedRemap> g_combinedRemaps;

struct DeferredSprite
{
    Texture3D texture;
    const byte* remap;
    Vertex3D vertices[4];
    float depth = 0;  // drawn far to near
    float light = -1; // its light (lightsByDistance: setLight)
    // A thing's picture below its floor, laid on the floor (drawSprite).
    bool hasStrip = false;
    Vertex3D strip[4];
};
std::vector<DeferredSprite> g_translucent;

float depthOf(float x, float y)
{
    return (x - g_frame.ex) * g_frame.fx + (y - g_frame.ey) * g_frame.fy;
}

// The hardware view, as columns for occlusion: its half angle each side,
// and a degree more so walls just past the edge still count. Doom's own
// column table (viewangletox) ends at its clip angle, inside the hardware
// view: the strip beyond it fell into the edge columns, which could never
// be marked solid, and the walk went on through everything behind walls
// there.
constexpr int kColumns = 320;
angle_t g_wide = ANG45 + ANG45 / 45; // set for each frame (drawScene)
// How far sideways (per unit ahead) the view reaches, with a margin: 1.1
// for Doom's 90 degrees, more for a wider view (WIDE: some 56 degrees each
// side). Set for each frame (drawScene).
float g_reach = 1.1f;

// Where each direction lies across the view, in columns (as viewangletox,
// over the wider view), unrounded: FINEANGLES / 2 directions and the one
// past the last.
const std::array<float, FINEANGLES / 2 + 1>& angleColumns()
{
    static std::array<float, FINEANGLES / 2 + 1> columns;
    static angle_t builtFor = 0;
    PER_GAME(columns, builtFor);
    if (builtFor != g_wide) {
        builtFor = g_wide;
        constexpr float kRadians = 6.28318530718f / 4294967296.0f;
        const float wide = static_cast<float>(g_wide) * kRadians;
        const float edge = std::tan(wide);
        for (int i = 0; i <= FINEANGLES / 2; ++i) {
            const auto angle =
                static_cast<int>((static_cast<angle_t>(i) << ANGLETOFINESHIFT) - ANG90);
            const float r = std::clamp(static_cast<float>(angle) * kRadians, -wide, wide);
            columns[i] = std::clamp(kColumns * 0.5f * (1.0f - std::tan(r) / edge), 0.0f,
                                    static_cast<float>(kColumns));
        }
    }
    return columns;
}

// A direction's place across the view (its angle from the view's, plus
// ANG90: 0 to ANG180), between the table's two nearest entries: the same
// angle the same place, to a small part of a column.
float columnAt(angle_t fromRight)
{
    // The view's edges exactly (the table's entries fall either side of
    // them: a span clipped at the left edge began at 0.045, and nothing
    // reaching that edge was ever hidden).
    if (fromRight >= ANG90 + g_wide)
        return 0.0f;
    if (fromRight <= ANG90 - g_wide)
        return static_cast<float>(kColumns);
    const auto& columns = angleColumns();
    const angle_t index = fromRight >> ANGLETOFINESHIFT;
    const float part = static_cast<float>(fromRight & ((1u << ANGLETOFINESHIFT) - 1)) /
                       static_cast<float>(1u << ANGLETOFINESHIFT);
    return columns[index] + (columns[index + 1] - columns[index]) * part;
}

// The view's span [x1, x2) between the directions to two map points (a
// left of b when facing them), in columns, unrounded: R_AddLine's angle
// clipping, with Doom's angles and a column table (lookups, unlike
// atan2/tan). False when the span lies outside the view or faces away (180
// degrees or more).
// (From the angles to the two points: R_PointToAngle.)
bool columnSpanOf(angle_t to1, angle_t to2, float& x1, float& x2)
{
    angle_t angle1 = to1 - R_View().view.angle;
    angle_t angle2 = to2 - R_View().view.angle;
    const angle_t span = angle1 - angle2;
    if (span >= ANG180)
        return false;
    angle_t tspan = angle1 + g_wide;
    if (tspan > 2 * g_wide) {
        tspan -= 2 * g_wide;
        if (tspan >= span)
            return false; // off the left edge
        angle1 = g_wide;
    }
    tspan = g_wide - angle2;
    if (tspan > 2 * g_wide) {
        tspan -= 2 * g_wide;
        if (tspan >= span)
            return false; // off the right edge
        angle2 = -g_wide;
    }
    x1 = columnAt(angle1 + ANG90);
    x2 = columnAt(angle2 + ANG90);
    return true;
}

// The angle from the eye to each map vertex (R_PointToAngle, an integer
// division and a table), worked out once a frame: the segs meeting at a
// vertex share it. The angle and the frame it is for side by side: one
// cache line read per vertex, not one from each of two arrays.
struct VertexAngle
{
    angle_t angle;
    unsigned frame;
};
std::vector<VertexAngle> g_vertexAngle;
unsigned g_angleFrame = 0;

angle_t vertexAngle(const vertex_t* v)
{
    const auto i = static_cast<std::size_t>(v - &P_Level().vertexes[0]);
    if (i >= g_vertexAngle.size())
        return R_PointToAngle(v->x, v->y);
    VertexAngle& cached = g_vertexAngle[i];
    if (cached.frame != g_angleFrame)
        cached = {R_PointToAngle(v->x, v->y), g_angleFrame};
    return cached.angle;
}

// Doom's diminishing light: colormap = startmap - 1280 / distance, where
// startmap grows as the sector gets darker (R_InitLightTables). The colormap
// is turned into a brightness the hardware multiplies the texel by.
// `falloff`: 1280 / depth (lightFalloff), worked out once for a point lit
// more than once (a subsector's floor and ceiling share their corners).
float lightFalloff(float depth)
{
    return 1280.0f / std::max(depth, 1.0f);
}

// lightColorOf's part that depends on the light only: worked out once for
// all of a plane's corners.
struct LightBase
{
    bool fixed;     // a fixed colormap: full bright
    float startmap; // the light's first colormap
};

LightBase lightBaseOf(int lightnum)
{
    if (g_frame.fixedRemap)
        return {true, 0.0f};
    lightnum = std::clamp(lightnum, 0, LIGHTLEVELS - 1);
    const int startmap = (LIGHTLEVELS - 1 - lightnum) * 2 * NUMCOLORMAPS / LIGHTLEVELS;
    return {false, static_cast<float>(startmap)};
}

std::uint32_t lightColorAt(const LightBase& base, float falloff)
{
    if (base.fixed)
        return 0xffffffffu;
    float level = base.startmap - falloff;
    level = std::clamp(level, 0.0f, static_cast<float>(NUMCOLORMAPS - 1));
    const auto b = static_cast<std::uint32_t>(255.0f * (NUMCOLORMAPS - level) / NUMCOLORMAPS);
    return 0xff000000u | b << 16 | b << 8 | b;
}

std::uint32_t lightColorOf(int lightnum, float falloff)
{
    return lightColorAt(lightBaseOf(lightnum), falloff);
}

std::uint32_t lightColor(int lightnum, float depth)
{
    return lightColorOf(lightnum, lightFalloff(depth));
}

// A renderer that lights by distance: the light it is given (setLight),
// none (below 0) for a fixed colormap.
float startmapOf(int lightnum)
{
    const LightBase base = lightBaseOf(lightnum);
    return base.fixed ? -1.0f : base.startmap;
}

// ---------------------------------------------------------------------------
// Occlusion
// ---------------------------------------------------------------------------
//
// The view is walked front to back, so once a solid wall (one-sided, or a
// closed door) covers part of the view, nothing further away can show there:
// Doom's visibility rule (R_AddLine, R_CheckBBox, its solidsegs) across the
// hardware view, in columns (kColumns, see angleColumns) but not rounded to
// them: what solid walls cover is kept as spans, joined where they touch
// (walls meeting at a corner share its vertex, so their ends are the same
// number: no crack between them). A span is hidden only inside one of them.
// (Rounded to whole columns, two walls with a gap narrower than a column
// between them both covered it, and what showed through, often the sky,
// was culled: a flickering sliver of the background.)

struct SolidSpan
{
    float x1, x2;
};
std::vector<SolidSpan> g_solid; // in order across the view, apart

// (A hair wider, the span tested: rounding can only let geometry through.)
constexpr float kSpanMargin = 1.0f / 64;

bool columnsHidden(float x1, float x2)
{
    x1 = std::max(x1 - kSpanMargin, 0.0f);
    x2 = std::min(x2 + kSpanMargin, static_cast<float>(kColumns));
    // The last solid span starting at or before x1: it alone can hold it.
    const auto after = std::upper_bound(g_solid.begin(), g_solid.end(), x1,
                                        [](float x, const SolidSpan& s) { return x < s.x1; });
    return after != g_solid.begin() && std::prev(after)->x2 >= x2;
}

void markColumnsSolid(float x1, float x2)
{
    x1 = std::max(x1, 0.0f);
    x2 = std::min(x2, static_cast<float>(kColumns));
    if (!(x2 > x1))
        return;
    // The spans it touches or overlaps, joined with it into one.
    auto first = std::lower_bound(g_solid.begin(), g_solid.end(), x1,
                                  [](const SolidSpan& s, float x) { return s.x2 < x; });
    auto last = first;
    while (last != g_solid.end() && last->x1 <= x2) {
        x1 = std::min(x1, last->x1);
        x2 = std::max(x2, last->x2);
        ++last;
    }
    first = g_solid.erase(first, last);
    g_solid.insert(first, {x1, x2});
}

// R_CheckBBox: false when the box is hidden or outside the view.
bool boxUnoccluded(const fixed_t* box)
{
    const platform::PhaseScope phase(platform::Phase::TreeBox);
    int boxx;
    if (R_View().view.x <= box[BOXLEFT])
        boxx = 0;
    else if (R_View().view.x < box[BOXRIGHT])
        boxx = 1;
    else
        boxx = 2;
    int boxy;
    if (R_View().view.y >= box[BOXTOP])
        boxy = 0;
    else if (R_View().view.y > box[BOXBOTTOM])
        boxy = 1;
    else
        boxy = 2;
    const int boxpos = (boxy << 2) + boxx;
    if (boxpos == 5)
        return true; // the eye is inside

    // The two corners that bound the box as seen from the eye.
    static const int corners[12][4] = {{3, 0, 2, 1}, {3, 0, 2, 0}, {3, 1, 2, 0}, {0},
                                       {2, 0, 2, 1}, {0, 0, 0, 0}, {3, 1, 3, 0}, {0},
                                       {2, 0, 3, 1}, {2, 1, 3, 1}, {2, 1, 3, 0}};
    const int* c = corners[boxpos];
    // Sitting on a line: the box surrounds the eye's side, always visible
    // (R_CheckBBox). Without this, boxes right beside the player were culled
    // and floor near the player vanished at some positions and angles.
    const angle_t to1 = R_PointToAngle(box[c[0]], box[c[1]]);
    const angle_t to2 = R_PointToAngle(box[c[2]], box[c[3]]);
    if (to1 - to2 >= ANG180)
        return true;
    float x1;
    float x2;
    if (!columnSpanOf(to1, to2, x1, x2)) // (the same two angles)
        return false;
    return !columnsHidden(x1, x2);
}

bool boxVisible(const fixed_t* box)
{
    const platform::PhaseScope phase(platform::Phase::TreeBox);
    const float x0 = toFloat(box[BOXLEFT]);
    const float x1 = toFloat(box[BOXRIGHT]);
    const float y0 = toFloat(box[BOXBOTTOM]);
    const float y1 = toFloat(box[BOXTOP]);
    if (g_frame.ex >= x0 && g_frame.ex <= x1 && g_frame.ey >= y0 && g_frame.ey <= y1)
        return true;
    // The corners share their x and y: each product worked out once (the
    // same products and sums as corner by corner), and the corners looked
    // at only until all three tests have passed.
    const float dx[2] = {x0 - g_frame.ex, x1 - g_frame.ex};
    const float dy[2] = {y0 - g_frame.ey, y1 - g_frame.ey};
    const float depthX[2] = {dx[0] * g_frame.fx, dx[1] * g_frame.fx};
    const float depthY[2] = {dy[0] * g_frame.fy, dy[1] * g_frame.fy};
    const float lateralX[2] = {dx[0] * g_frame.rx, dx[1] * g_frame.rx};
    const float lateralY[2] = {dy[0] * g_frame.ry, dy[1] * g_frame.ry};
    constexpr int kCorner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}}; // (x, y) as before
    bool anyRight = false, anyLeft = false, anyAhead = false;
    for (const auto& c : kCorner) {
        const float depth = depthX[c[0]] + depthY[c[1]];
        const float lateral = lateralX[c[0]] + lateralY[c[1]];
        const float reach = depth * g_reach; // the view's half angle, with a margin
        anyRight |= reach - lateral >= 0;    // inside the right edge
        anyLeft |= reach + lateral >= 0;     // inside the left edge
        anyAhead |= depth >= -1.0f;
        if (anyRight && anyLeft && anyAhead)
            return true;
    }
    return false;
}

// DRAW DISTANCE: the box lies wholly farther from the eye than the view
// goes (its nearest point, on the map). Called only with a distance set,
// and kept with the rarely run code: at FULL the walk's own code is as it
// was (on the PSP, whose instruction cache the walk overfills, a few bytes
// more there cost several percent).
[[gnu::noinline, gnu::cold]] bool beyondDrawDistance(const fixed_t* box)
{
    const float dx =
        std::max({toFloat(box[BOXLEFT]) - g_frame.ex, g_frame.ex - toFloat(box[BOXRIGHT]), 0.0f});
    const float dy =
        std::max({toFloat(box[BOXBOTTOM]) - g_frame.ey, g_frame.ey - toFloat(box[BOXTOP]), 0.0f});
    return dx * dx + dy * dy > g_frame.drawDistance2;
}

Vertex3D vertex(float u, float v, std::uint32_t color, float x, float y, float z)
{
    return {u, v, color, x, y, z};
}

// A seg's points from v1 to v2: its ends and the floor corners along it,
// with each point's distance from v1 (the texture column it shows), and
// each point's light: worked out at the first wall section built (prepare,
// light), once for the seg's sections (each section lit every inner point
// twice, as the end of one piece and the start of the next). A section
// drawn from kept vertices needs none of it.
std::vector<Point> g_wallPoints;
std::vector<float> g_wallAlong;
std::vector<std::uint32_t> g_wallColors;

struct WallPoints
{
    const seg_t* seg;
    int lightnum;
    mutable const Point* points = nullptr;
    mutable const float* along = nullptr;
    mutable std::uint32_t* colors = nullptr;
    mutable int count = 0;
    mutable bool lit = false;

    void prepare() const
    {
        if (points)
            return;
        const platform::PhaseScope phase(platform::Phase::WallPoints);
        const Point a{toFloat(seg->v1->x), toFloat(seg->v1->y)};
        const Point b{toFloat(seg->v2->x), toFloat(seg->v2->y)};
        g_wallPoints.clear();
        g_wallPoints.push_back(a);
        const auto index = static_cast<int>(seg - P_Level().segs);
        g_wallPoints.insert(g_wallPoints.end(), g_segPoints.begin() + segPointsFirst(index),
                            g_segPoints.begin() + segPointsFirst(index + 1));
        g_wallPoints.push_back(b);
        g_wallAlong.resize(g_wallPoints.size());
        for (std::size_t i = 0; i < g_wallPoints.size(); ++i) {
            const float dx = g_wallPoints[i].x - a.x;
            const float dy = g_wallPoints[i].y - a.y;
            g_wallAlong[i] = std::sqrt(dx * dx + dy * dy);
        }
        g_wallColors.resize(g_wallPoints.size());
        points = g_wallPoints.data();
        along = g_wallAlong.data();
        colors = g_wallColors.data();
        count = static_cast<int>(g_wallPoints.size());
    }

    void light() const
    {
        prepare();
        if (lit)
            return;
        const platform::PhaseScope phase(platform::Phase::WallLight);
        for (int i = 0; i < count; ++i)
            colors[i] = g_frame.gpuLight ? 0xffffffffu
                                         : lightColor(lightnum, depthOf(points[i].x, points[i].y));
        lit = true;
    }
};

// ---------------------------------------------------------------------------
// Kept vertices (Renderer3D::keepsVertices)
// ---------------------------------------------------------------------------

// A floor's, or a wall section's, polygons in the renderer's memory with
// what they were built from: drawn from there while that stays the same,
// built anew when it changes (a door, a lift, a scrolling texture).
struct KeptPlane
{
    Vertex3D* vertices = nullptr;
    int count = 0;
    float z = 0, xoffs = 0, yoffs = 0;
    angle_t rotation = 0;
    bool plain = false;

    bool sameAs(const KeptPlane& o) const
    {
        return z == o.z && xoffs == o.xoffs && yoffs == o.yoffs && rotation == o.rotation &&
               plain == o.plain;
    }
};
struct KeptWall
{
    Vertex3D* vertices = nullptr;
    int count = 0;
    float zlow = 0, zhigh = 0, u0 = 0, row = 0;
    // Its texture's sizes (0: a sky's, depth only).
    int width = 0, height = 0, imageHeight = 0;

    bool sameAs(const KeptWall& o) const
    {
        return zlow == o.zlow && zhigh == o.zhigh && u0 == o.u0 && row == o.row &&
               width == o.width && height == o.height && imageHeight == o.imageHeight;
    }
};
enum WallSection
{
    kUpper,
    kLower,
    kMiddle,
    kSkyAbove, // a sky ceiling's wall, up to the sky's top
    kSkyGap,   // between two sky ceilings
    kWallSections
};
std::vector<KeptPlane> g_keptPlanes;                          // [subsector * 2 + ceiling]
std::vector<std::array<KeptWall, kWallSections>> g_keptWalls; // [seg]
std::vector<Vertex3D> g_keptScratch; // polygons built, before they are kept

// Kept vertices drawn this frame (the renderer keeps them, the light is
// the GPU's, no fog pass: their vertices do not change with the view).
bool keeping()
{
    return g_frame.keep && !g_frame.fade;
}

template <typename Kept>
void letGo(Kept& kept)
{
    if (kept.vertices)
        g_frame.renderer->releaseKept(kept.vertices, kept.count);
    kept.vertices = nullptr;
    kept.count = 0;
}

// Kept vertices built from what `built` holds.
template <typename Kept>
bool current(const Kept& kept, const Kept& built)
{
    return kept.vertices && kept.sameAs(built);
}

// Keeps g_keptScratch's vertices, built from what `built` holds, in place
// of the ones before. false: no room (none kept).
template <typename Kept>
bool keepScratch(Kept& kept, const Kept& built)
{
    letGo(kept);
    const auto count = static_cast<int>(g_keptScratch.size());
    Vertex3D* const vertices = count > 0 ? g_frame.renderer->keepVertices(count) : nullptr;
    if (!vertices)
        return false;
    std::memcpy(vertices, g_keptScratch.data(), g_keptScratch.size() * sizeof(Vertex3D));
    kept = built;
    kept.vertices = vertices;
    kept.count = count;
    return true;
}

// A wall section's quads from zlow to zhigh along the seg's points. `u0` is
// the texture column at the first, `rowAtTop` the texture row at zhigh.
// Split at the points (shared with the floors, and close enough for
// lighting) and, for textures whose height is not a power of two, at each
// vertical repeat (the hardware can only repeat power-of-two images).
// f(quad) for each, in order.
template <typename F>
void forEachWallQuad(const CachedImage* image, const WallPoints& wall, float u0, float zlow,
                     float zhigh, float rowAtTop, std::uint32_t alpha, F&& f)
{
    // The texture's sizes are powers of two: times one over them is the
    // same as divided by them (one rounding of the same value), in a
    // fraction of a divide's time.
    assert((image->texture.width & (image->texture.width - 1)) == 0 &&
           (image->texture.height & (image->texture.height - 1)) == 0);
    const float perU = 1.0f / static_cast<float>(image->texture.width);
    const float perV = 1.0f / static_cast<float>(image->texture.height);
    const auto h = static_cast<float>(image->height);
    const bool repeatsNatively = image->height == image->texture.height;
    wall.light();
    for (int i = 0; i + 1 < wall.count; ++i) {
        const Point p0 = wall.points[i];
        const Point p1 = wall.points[i + 1];
        const float ua = (u0 + wall.along[i]) * perU;
        const float ub = (u0 + wall.along[i + 1]) * perU;
        const std::uint32_t ca = (wall.colors[i] & 0xffffffu) | alpha;
        const std::uint32_t cb = (wall.colors[i + 1] & 0xffffffu) | alpha;

        auto emit = [&](float ztop, float zbottom, float vtop, float vbottom) {
            const Vertex3D quad[4] = {
                vertex(ua, vtop, ca, p0.x, p0.y, ztop),
                vertex(ub, vtop, cb, p1.x, p1.y, ztop),
                vertex(ub, vbottom, cb, p1.x, p1.y, zbottom),
                vertex(ua, vbottom, ca, p0.x, p0.y, zbottom),
            };
            f(quad, (p0.x + p1.x) / 2, (p0.y + p1.y) / 2);
        };

        if (repeatsNatively) {
            emit(zhigh, zlow, rowAtTop * perV, (rowAtTop + zhigh - zlow) * perV);
            continue;
        }
        float row = rowAtTop;
        float z = zhigh;
        for (int guard = 0; z > zlow && guard < 64; ++guard) {
            const float local = row - std::floor(row / h) * h;
            const float dz = std::min(h - local, z - zlow);
            emit(z, z - dz, local * perV, (local + dz) * perV);
            row += dz;
            z -= dz;
        }
    }
}

// Draws a wall section (see forEachWallQuad); with `kept`, from kept
// vertices when it can (keeping).
void drawWall(int tex, Blend3D blend, const WallPoints& wall, float u0, float zlow, float zhigh,
              float rowAtTop, KeptWall* kept = nullptr)
{
    // Translucent (Boom's 260): two thirds the texture, drawn after the
    // solid geometry.
    const std::uint32_t alpha = blend == Blend3D::Translucent ? 0xa8000000u : 0xff000000u;
    if (zhigh <= zlow || tex <= 0)
        return;
    platform::setPhase(platform::Phase::WallImage);
    const CachedImage* image = wallImage(tex);
    const platform::PhaseScope phase(platform::Phase::WallBuild);
    const float light = g_frame.gpuLight ? startmapOf(wall.lightnum) : -1.0f;
    if (g_frame.gpuLight)
        g_frame.renderer->setLight(light);

    if (kept && blend != Blend3D::Translucent && keeping()) {
        KeptWall built;
        built.zlow = zlow;
        built.zhigh = zhigh;
        built.u0 = u0;
        built.row = rowAtTop;
        built.width = image->texture.width;
        built.height = image->texture.height;
        built.imageHeight = image->height;
        bool ready = current(*kept, built);
        if (!ready) {
            g_keptScratch.clear();
            forEachWallQuad(image, wall, u0, zlow, zhigh, rowAtTop, alpha,
                            [](const Vertex3D* quad, float, float) {
                                g_keptScratch.insert(g_keptScratch.end(), quad, quad + 4);
                            });
            ready = keepScratch(*kept, built);
        }
        if (ready) {
            for (int i = 0; i + 4 <= kept->count; i += 4)
                g_frame.renderer->drawKept(image->texture, blend, kept->vertices + i, 4);
            return;
        }
    }

    forEachWallQuad(image, wall, u0, zlow, zhigh, rowAtTop, alpha,
                    [&](const Vertex3D* quad, float midX, float midY) {
                        if (blend == Blend3D::Translucent) {
                            DeferredSprite deferred{image->texture, g_frame.remap, {}, 0};
                            std::copy(quad, quad + 4, deferred.vertices);
                            deferred.light = light;
                            deferred.depth = depthOf(midX, midY);
                            g_translucent.push_back(deferred);
                            return;
                        }
                        g_frame.renderer->drawPolygon(image->texture, blend, quad, 4);
                        if (g_frame.fade)
                            drawFog(g_frame.fade, image->texture, quad, 4);
                    });
}

// A depth-only wall marked as its sky's (see skyMark).
void drawSkyWall(const WallPoints& wall, float zlow, float zhigh, int mark,
                 KeptWall* kept = nullptr)
{
    g_frame.renderer->setSkyMark(mark);
    auto forEachQuad = [&](auto&& f) {
        wall.prepare();
        for (int i = 0; i + 1 < wall.count; ++i) {
            const Point p0 = wall.points[i];
            const Point p1 = wall.points[i + 1];
            const Vertex3D quad[4] = {
                vertex(0, 0, 0xffffffffu, p0.x, p0.y, zhigh),
                vertex(0, 0, 0xffffffffu, p1.x, p1.y, zhigh),
                vertex(0, 0, 0xffffffffu, p1.x, p1.y, zlow),
                vertex(0, 0, 0xffffffffu, p0.x, p0.y, zlow),
            };
            f(quad);
        }
    };
    if (kept && keeping()) {
        KeptWall built;
        built.zlow = zlow;
        built.zhigh = zhigh;
        bool ready = current(*kept, built);
        if (!ready) {
            g_keptScratch.clear();
            forEachQuad([](const Vertex3D* quad) {
                g_keptScratch.insert(g_keptScratch.end(), quad, quad + 4);
            });
            ready = keepScratch(*kept, built);
        }
        if (ready) {
            for (int i = 0; i + 4 <= kept->count; i += 4)
                g_frame.renderer->drawKept({}, Blend3D::DepthOnly, kept->vertices + i, 4);
            g_frame.renderer->setSkyMark(0);
            return;
        }
    }
    forEachQuad([](const Vertex3D* quad) {
        g_frame.renderer->drawPolygon({}, Blend3D::DepthOnly, quad, 4);
    });
    g_frame.renderer->setSkyMark(0);
}

// `front` and `back`: the seg's sectors as the view sees them (R_FakeFlat on
// Boom maps; back null for a one-sided seg), worked out by the caller.
void drawSeg(const seg_t& seg, const sector_t* front, const sector_t* back)
{
    const platform::PhaseScope phase(platform::Phase::WallPrep);
    const Point a{toFloat(seg.v1->x), toFloat(seg.v1->y)};
    const Point b{toFloat(seg.v2->x), toFloat(seg.v2->y)};
    // Only the front (right) side of a seg is drawn.
    const float side = (g_frame.ey - a.y) * (b.x - a.x) - (g_frame.ex - a.x) * (b.y - a.y);
    if (side >= 0)
        return;

    platform::setPhase(platform::Phase::WallSectors);
    const line_t* line = seg.linedef;
    const side_t* sidedef = seg.sidedef;

    int lightnum = (front->lightlevel >> LIGHTSEGSHIFT) + g_frame.extralight;
    if (seg.v1->y == seg.v2->y)
        lightnum--;
    else if (seg.v1->x == seg.v2->x)
        lightnum++;
    const WallPoints wall{&seg, lightnum};
    // Its kept sections (keeping).
    KeptWall* const kept =
        g_keptWalls.empty() ? nullptr
                            : g_keptWalls[static_cast<std::size_t>(&seg - P_Level().segs)].data();
    auto section = [kept](WallSection which) { return kept ? kept + which : nullptr; };

    const float u0 = toFloat(seg.offset + sidedef->textureoffset);
    const float rowoffset = toFloat(sidedef->rowoffset);
    float worldtop = toFloat(front->ceilingheight);
    const float worldbottom = toFloat(front->floorheight);

    // Under a sky ceiling, the wall goes on up as sky to the sky's top: the
    // software renderer clips its columns there, nothing beyond shows over
    // it. Not where the other side's ceiling is sky too: it then takes the
    // higher of the two, and what is beyond shows (a building's top above a
    // courtyard's ceiling: Ultimate DOOM E1M1's, cut by the courtyard's sky
    // plane while that was drawn at the courtyard's height).
    if (front->ceilingpic == R_Data().skyflatnum &&
        (!back || back->ceilingpic != R_Data().skyflatnum))
        drawSkyWall(wall, worldtop, g_frame.skyTop, skyMark(skyKeyOf(seg.frontsector, front, true)),
                    section(kSkyAbove));

    if (!back) {
        const int tex = R_Data().texturetranslation[sidedef->midtexture];
        const float ref = (line->flags & ML_DONTPEGBOTTOM)
                              ? worldbottom + static_cast<float>(R_TextureHeight(tex))
                              : worldtop;
        drawWall(tex, Blend3D::Opaque, wall, u0, worldbottom, worldtop, ref - worldtop + rowoffset,
                 section(kMiddle));
        return;
    }

    const float worldhigh = toFloat(back->ceilingheight);
    const float worldlow = toFloat(back->floorheight);

    // Both ceilings are sky: no upper wall, the sky continues (its mark
    // fills the gap).
    if (front->ceilingpic == R_Data().skyflatnum && back->ceilingpic == R_Data().skyflatnum) {
        if (worldhigh < worldtop)
            drawSkyWall(wall, worldhigh, worldtop, skyMark(skyKeyOf(seg.frontsector, front, true)),
                        section(kSkyGap));
        worldtop = worldhigh;
    }

    if (worldhigh < worldtop) {
        const int tex = R_Data().texturetranslation[sidedef->toptexture];
        const float ref = (line->flags & ML_DONTPEGTOP)
                              ? worldtop
                              : worldhigh + static_cast<float>(R_TextureHeight(tex));
        drawWall(tex, Blend3D::Opaque, wall, u0, worldhigh, worldtop, ref - worldtop + rowoffset,
                 section(kUpper));
    }
    if (worldlow > worldbottom) {
        const int tex = R_Data().texturetranslation[sidedef->bottomtexture];
        const float ref = (line->flags & ML_DONTPEGBOTTOM) ? worldtop : worldlow;
        drawWall(tex, Blend3D::Opaque, wall, u0, worldbottom, worldlow, ref - worldlow + rowoffset,
                 section(kLower));
    }
    if (sidedef->midtexture) {
        // Masked middle texture: one texture height, inside the opening.
        const int tex = R_Data().texturetranslation[sidedef->midtexture];
        const auto h = static_cast<float>(R_TextureHeight(tex));
        const float openTop = std::min(toFloat(front->ceilingheight), worldhigh);
        const float openBottom = std::max(worldbottom, worldlow);
        const float ref = ((line->flags & ML_DONTPEGBOTTOM) ? openBottom + h : openTop) + rowoffset;
        const float zhigh = std::min(openTop, ref);
        const float zlow = std::max(openBottom, ref - h);
        const Blend3D blend =
            P_Rules().boom && line->translucent ? Blend3D::Translucent : Blend3D::Masked;
        drawWall(tex, blend, wall, u0, zlow, zhigh, ref - zhigh, section(kMiddle));
    }
}

// A subsector's corners' light falloff (lightFalloff), shared by its floor
// and ceiling: worked out by the first of them drawn (drawSubsector clears it).
std::vector<float> g_planeFalloff;
bool g_planeFalloffReady = false;

#ifdef PSP
// A textured flat's corners, neither turned nor at a fixed light, worked
// out in MIPS (platform/psp/FloorCorners.S): the same vertices as the loop
// in drawPlane, in fewer instructions. (Its offsets: the routine's.)
struct FloorCornersJob
{
    Vertex3D* out;
    const Point* points;
    const float* falloff;
    int count;
    float xoffs, yoffs, z, startmap;
};
static_assert(sizeof(Vertex3D) == 24 && sizeof(Point) == 8 && offsetof(FloorCornersJob, out) == 0 &&
              offsetof(FloorCornersJob, points) == 4 && offsetof(FloorCornersJob, falloff) == 8 &&
              offsetof(FloorCornersJob, count) == 12 && offsetof(FloorCornersJob, xoffs) == 16 &&
              offsetof(FloorCornersJob, startmap) == 28);
extern "C" void hw_floor_corners(const FloorCornersJob* job);
#endif

void drawPlane(const SubsectorGeometry& geometry, const sector_t* sector, bool ceiling, int light)
{
    const platform::PhaseScope phase(platform::Phase::FloorSetup);
    const int pic = ceiling ? sector->ceilingpic : sector->floorpic;
    const bool sky = pic == R_Data().skyflatnum;
    // (A sky ceiling at the sky's top: see drawSeg.)
    const float z = sky && ceiling ? g_frame.skyTop
                                   : toFloat(ceiling ? sector->ceilingheight : sector->floorheight);
    if (ceiling ? g_frame.ez >= z : g_frame.ez <= z)
        return; // seen from behind
    if (sky && hwTest() == HwTest::NoSkyMask)
        return;
    Texture3D texture;
    const bool plain = hwTest() == HwTest::PlainFloors;
    if (plain)
        texture = {g_plainPixels, 16, 16};
    else if (!sky)
        texture = flatImage(pic)->texture;
    const Blend3D blend = sky ? Blend3D::DepthOnly : Blend3D::Opaque;
    const int lightnum = (light >> LIGHTSEGSHIFT) + g_frame.extralight;
    // A sky: its surface marks the stencil.
    const int mark = sky ? skyMark(skyKeyOf(g_frame.realSector, sector, ceiling)) : 0;
    g_frame.renderer->setSkyMark(mark);

    // Boom's scrolled flats, ID24's turned ones.
    const float xoffs = toFloat(ceiling ? sector->ceiling_xoffs : sector->floor_xoffs);
    const float yoffs = toFloat(ceiling ? sector->ceiling_yoffs : sector->floor_yoffs);
    const angle_t rotation = ceiling ? sector->ceiling_rotation : sector->floor_rotation;
    const float rs = rotation ? toFloat(finesine[rotation >> ANGLETOFINESHIFT]) : 0.0f;
    const float rc = rotation ? toFloat(finecosine[rotation >> ANGLETOFINESHIFT]) : 1.0f;

    platform::setPhase(platform::Phase::FloorBuild);
    Vertex3D vertices[kMaxPolygonVertices];
    // Drawn from kept vertices (keeping): corner(p) each corner's vertex,
    // when what they are built from changed. false: not kept.
    auto drawKeptPlane = [&](auto&& corner) {
        if (!keeping() || g_keptPlanes.empty())
            return false;
        const auto index = static_cast<std::size_t>(&geometry - g_subsectorGeometry.data()) * 2 +
                           (ceiling ? 1 : 0);
        KeptPlane& kept = g_keptPlanes[index];
        const KeptPlane built{nullptr, 0, z, xoffs, yoffs, rotation, plain};
        if (!current(kept, built)) {
            g_keptScratch.clear();
            forEachPiece(geometry, [&](const Point* corners, int count) {
                for (int k = 0; k < count; ++k)
                    g_keptScratch.push_back(corner(corners[k]));
            });
            if (!keepScratch(kept, built))
                return false;
        }
        const Vertex3D* from = kept.vertices;
        forEachPiece(geometry, [&](const Point*, int count) {
            g_frame.renderer->drawKept(texture, blend, from, count);
            from += count;
        });
        return true;
    };
    if (sky) {
        // Depth only: no texture or light (the hardware draws no colour).
        auto corner = [z](const Point& p) { return vertex(0, 0, 0xffffffffu, p.x, p.y, z); };
        if (!drawKeptPlane(corner))
            forEachPiece(geometry, [&](const Point* corners, int count) {
                for (int k = 0; k < count; ++k)
                    vertices[k] = corner(corners[k]);
                g_frame.renderer->drawPolygon(texture, blend, vertices, count);
            });
        g_frame.renderer->setSkyMark(0);
        return;
    }
    if (g_frame.gpuLight) {
        // (Lit by the renderer: the corners white, the light given.)
        g_frame.renderer->setLight(startmapOf(lightnum));
        auto corner = [&](const Point& p) {
            float u = plain ? 0.0f : (p.x + xoffs) / 64.0f;
            float v = plain ? 0.0f : (yoffs - p.y) / 64.0f;
            if (rotation && !plain) {
                u = (p.x * rc - p.y * rs + xoffs) / 64.0f;
                v = (yoffs - (p.x * rs + p.y * rc)) / 64.0f;
            }
            return vertex(u, v, 0xffffffffu, p.x, p.y, z);
        };
        if (!drawKeptPlane(corner))
            forEachPiece(geometry, [&](const Point* corners, int count) {
                for (int k = 0; k < count; ++k)
                    vertices[k] = corner(corners[k]);
                g_frame.renderer->drawPolygon(texture, blend, vertices, count);
                if (g_frame.fade)
                    drawFog(g_frame.fade, texture, vertices, count);
            });
        g_frame.renderer->setSkyMark(0);
        return;
    }
    if (!g_planeFalloffReady) {
        const platform::PhaseScope lightPhase(platform::Phase::FloorLight);
        g_planeFalloff.clear();
        forEachPiece(geometry, [](const Point* corners, int count) {
            for (int k = 0; k < count; ++k)
                g_planeFalloff.push_back(lightFalloff(depthOf(corners[k].x, corners[k].y)));
        });
        g_planeFalloffReady = true;
    }
    const float* falloff = g_planeFalloff.data();
    const LightBase lightBase = lightBaseOf(lightnum);
    forEachPiece(geometry, [&](const Point* corners, int count) {
#ifdef PSP
        if (!plain && !rotation && !lightBase.fixed) {
            const FloorCornersJob job{vertices, corners, falloff, count,
                                      xoffs,    yoffs,   z,       lightBase.startmap};
            hw_floor_corners(&job);
            falloff += count;
        } else
#endif
            for (int k = 0; k < count; ++k, ++falloff) {
                const Point& p = corners[k];
                // Flats: u follows x, v follows -y, 64 units per repeat.
                float u = plain ? 0.0f : (p.x + xoffs) / 64.0f;
                float v = plain ? 0.0f : (yoffs - p.y) / 64.0f;
                if (rotation && !plain) {
                    // (As the software renderer turns them.)
                    u = (p.x * rc - p.y * rs + xoffs) / 64.0f;
                    v = (yoffs - (p.x * rs + p.y * rc)) / 64.0f;
                }
                vertices[k] = vertex(u, v, lightColorAt(lightBase, *falloff), p.x, p.y, z);
            }
        g_frame.renderer->drawPolygon(texture, blend, vertices, count);
        if (g_frame.fade && blend == Blend3D::Opaque)
            drawFog(g_frame.fade, texture, vertices, count);
    });
    g_frame.renderer->setSkyMark(0);
}

const byte* spriteRemap(const mobj_t* thing)
{
    const byte* colormap = colormapRemap(R_SectorColormap(thing->subsector->sector));
    const byte* translation = R_ThingTranslation(thing);
    if (!translation)
        return colormap;
    if (!colormap)
        return translation;
    for (const CombinedRemap& c : g_combinedRemaps)
        if (c.colormap == colormap && c.translation == translation)
            return c.table;
    CombinedRemap& combined = g_combinedRemaps.emplace_back();
    combined.colormap = colormap;
    combined.translation = translation;
    for (int i = 0; i < 256; ++i)
        combined.table[i] = colormap[translation[i]];
    return combined.table;
}

void drawSprite(const mobj_t* thing, int lightnum)
{
    if (R_InterpHidden(thing))
        return; // (your own, the view predicted elsewhere)
    // (Between tics, FRAME RATE 60: part way along the last tic's move.)
    const InterpPlace place = R_InterpThing(thing);
    const float tx = toFloat(place.x);
    const float ty = toFloat(place.y);
    const float depth = depthOf(tx, ty);
    if (depth < 4.0f)
        return;

    const ThingPicture picture = R_ThingPicture(thing, place);
    if (picture.lump < 0)
        return;
    const int lump = picture.lump;
    const bool flip = picture.flip;

    const CachedImage* image = spriteImage(lump);
    const float left = -toFloat(spriteoffset[lump]);
    const float right = left + toFloat(spritewidth[lump]);
    float top = toFloat(place.z + spritetopoffset[lump]);
    float bottom = top - static_cast<float>(image->height);
    // Many pictures reach a few pixels below the thing's feet (a monster's,
    // an item's base). The software renderer draws them over the floor, the
    // thing where it is; here the floor's depth would cut that part off. So
    // for a thing standing on its sector's floor, seen from above it, the
    // part below the floor is laid on the floor: each of its corners moved
    // along the line from the eye until it is just above the floor, where
    // it shows on the same pixels (the thing as high as in software), and
    // the floor no longer hides it (what stands in front still does). Seen
    // from below the floor (the part behind the floor's edge anyway), the
    // thing is lifted until its picture's bottom is on the floor, as GL
    // ports do. (Neither over Boom's deep water, whose visible floor is
    // another sector's.)
    const sector_t* sector = thing->subsector->sector;
    const float floor = toFloat(sector->floorheight);
    constexpr float kAboveFloor = 0.5f; // (above the floor's own depth)
    bool strip = false;
    float stripTop = 0;
    if (bottom < floor && sector->heightsec < 0 && std::fabs(toFloat(place.z) - floor) < 1.0f) {
        if (g_frame.ez > floor + kAboveFloor + 1.0f) {
            strip = true;
            stripTop = floor;
        } else {
            top += floor - bottom;
            bottom = floor;
        }
    }
    const float uMax = static_cast<float>(image->width) / static_cast<float>(image->texture.width);
    const float vMax =
        static_cast<float>(image->height) / static_cast<float>(image->texture.height);
    const float uLeft = flip ? uMax : 0.0f;
    const float uRight = flip ? 0.0f : uMax;

    const float lx = tx + g_frame.rx * left;
    const float ly = ty + g_frame.ry * left;
    const float rx = tx + g_frame.rx * right;
    const float ry = ty + g_frame.ry * right;

    const bool shadow = (thing->flags & MF_SHADOW) != 0;
    // Boom's translucent things, ID24's translucent frames: two-thirds
    // the sprite, as the TRANMAP draws them (a frame's own table is not
    // followed: the hardware blends).
    const bool translucent =
        !shadow && ((thing->flags & MF_TRANSLUCENT) || thing->state->tranmap >= 0);
    std::uint32_t color;
    float light = -1; // (lightsByDistance: none, as it is)
    if (shadow)
        color = 0x60000000u; // dark, partly transparent
    else if (thing->frame & FF_FULLBRIGHT)
        color = 0xffffffffu;
    else if (g_frame.gpuLight) {
        color = 0xffffffffu;
        light = startmapOf(lightnum);
    } else
        color = lightColor(lightnum, depth);
    if (translucent)
        color = (color & 0xffffffu) | 0xa8000000u;

    // (With a strip: the picture above the floor, then the strip below it.)
    const float split = strip ? stripTop : bottom;
    const float vSplit = strip ? vMax * (top - split) / (top - bottom) : vMax;
    DeferredSprite sprite{image->texture,
                          spriteRemap(thing),
                          {vertex(uLeft, 0, color, lx, ly, top),
                           vertex(uRight, 0, color, rx, ry, top),
                           vertex(uRight, vSplit, color, rx, ry, split),
                           vertex(uLeft, vSplit, color, lx, ly, split)}};
    sprite.light = light;
    if (strip) {
        // A point on the line from the eye, at the height just above the
        // floor: the same place on the screen, nearer.
        const float plane = floor + kAboveFloor;
        auto laid = [&](float u, float v, float x, float y, float z) {
            const float t = (plane - g_frame.ez) / (z - g_frame.ez);
            return vertex(u, v, color, g_frame.ex + t * (x - g_frame.ex),
                          g_frame.ey + t * (y - g_frame.ey), plane);
        };
        sprite.hasStrip = true;
        sprite.strip[0] = laid(uLeft, vSplit, lx, ly, split);
        sprite.strip[1] = laid(uRight, vSplit, rx, ry, split);
        sprite.strip[2] = laid(uRight, vMax, rx, ry, bottom);
        sprite.strip[3] = laid(uLeft, vMax, lx, ly, bottom);
    }
    if (shadow || translucent) {
        sprite.depth = depth;
        g_translucent.push_back(sprite);
        return;
    }
    g_frame.renderer->setRemap(sprite.remap);
    if (g_frame.gpuLight)
        g_frame.renderer->setLight(sprite.light);
    g_frame.renderer->drawPolygon(sprite.texture, Blend3D::Masked, sprite.vertices, 4);
    if (sprite.hasStrip)
        g_frame.renderer->drawPolygon(sprite.texture, Blend3D::Masked, sprite.strip, 4);
    if (const std::uint32_t fade =
            g_frame.fixedRemap ? 0 : fadeColor(R_SectorColormap(thing->subsector->sector))) {
        drawFog(fade, sprite.texture, sprite.vertices, 4);
        if (sprite.hasStrip)
            drawFog(fade, sprite.texture, sprite.strip, 4);
    }
    g_frame.renderer->setRemap(g_frame.remap);
}

// Whether a seg reaches the hardware view (90 degrees, with a margin).
bool segInView(const seg_t& seg)
{
    const Point ends[2] = {{toFloat(seg.v1->x), toFloat(seg.v1->y)},
                           {toFloat(seg.v2->x), toFloat(seg.v2->y)}};
    float depth[2];
    float lateral[2];
    for (int i = 0; i < 2; ++i) {
        const float dx = ends[i].x - g_frame.ex;
        const float dy = ends[i].y - g_frame.ey;
        depth[i] = dx * g_frame.fx + dy * g_frame.fy;
        lateral[i] = dx * g_frame.rx + dy * g_frame.ry;
    }
    const float kReach = g_reach; // a little beyond the view's half angle
    if (depth[0] < 1.0f && depth[1] < 1.0f)
        return false; // behind
    if (lateral[0] > kReach * depth[0] && lateral[1] > kReach * depth[1])
        return false; // right of the view
    if (-lateral[0] > kReach * depth[0] && -lateral[1] > kReach * depth[1])
        return false; // left of the view
    return true;
}

int g_subsectorsDrawn = 0; // this frame, for the performance log

// HW TEST PROFILE: where the walk's time goes, by part (each part's own
// time, with the renderer calls it makes; HwFrameStats::walkPartMicros).
enum WalkPart
{
    kPartTree,   // the BSP walk and its box tests
    kPartRooms,  // a subsector's setup (colormap, heights, bounds)
    kPartFloors, // floors and ceilings
    kPartWalls,  // segs: their view span, occlusion and walls
    kPartThings, // sprites
    kPartSky,
    kWalkParts
};
struct WalkProfile
{
    bool on = false;
    int part = kPartTree;
    std::uint64_t mark = 0;
    std::uint32_t micros[kWalkParts] = {};
    int switches = 0;
};
WalkProfile g_walk;
static_assert(kWalkParts == std::size(HwFrameStats{}.walkPartMicros));

void walkSwitch(int part)
{
    const std::uint64_t now = platform::system().microseconds();
    g_walk.micros[g_walk.part] += static_cast<std::uint32_t>(now - g_walk.mark);
    g_walk.mark = now;
    g_walk.part = part;
    ++g_walk.switches;
}

// The part timed while it lives (nothing when not profiling).
class WalkScope
{
public:
    explicit WalkScope(int part) : phase_(phaseOf(part))
    {
        if (!g_walk.on)
            return;
        saved_ = g_walk.part;
        walkSwitch(part);
    }
    ~WalkScope()
    {
        if (saved_ >= 0)
            walkSwitch(saved_);
    }
    WalkScope(const WalkScope&) = delete;
    WalkScope& operator=(const WalkScope&) = delete;

private:
    static platform::Phase phaseOf(int part)
    {
        constexpr platform::Phase kPhases[kWalkParts] = {
            platform::Phase::Tree,  platform::Phase::Rooms,   platform::Phase::Floors,
            platform::Phase::Walls, platform::Phase::Sprites, platform::Phase::Sky};
        return kPhases[part];
    }
    platform::PhaseScope phase_; // (HW TEST SAMPLE)
    int saved_ = -1;
};

void drawSubsector(int num)
{
    WalkScope rooms(kPartRooms);
    ++g_subsectorsDrawn;
    const subsector_t& sub = P_Level().subsectors[num];
    sector_t* const real = sub.sector;
    sector_t* sector = real;
    // Boom maps: as the view sees it (deep water), its planes' lights.
    int floorlight = real->lightlevel;
    int ceilinglight = real->lightlevel;
    if (P_Rules().boom) {
        static sector_t temp;
        sector = R_FakeFlat(real, &temp, &floorlight, &ceilinglight, false);
    }

    // Its colormap: an ID24 tint, or the view's (Boom's 242).
    g_frame.remap = colormapRemap(R_SectorColormap(real));
    g_frame.fade = g_frame.fixedRemap ? 0 : fadeColor(R_SectorColormap(real));
    g_frame.realSector = real;
    g_frame.renderer->setRemap(g_frame.remap);

    const SubsectorGeometry& geometry = g_subsectorGeometry[num];
    platform::setPhase(platform::Phase::RoomZ);
    // Heights: the sector's, and its neighbours' where walls step to them
    // (an upper or lower wall reaches the other side's ceiling or floor).
    float minZ = std::min(toFloat(sector->floorheight), toFloat(real->floorheight));
    float maxZ = std::max(toFloat(sector->ceilingheight), toFloat(real->ceilingheight));
    for (int i = 0; i < sub.numlines; ++i) {
        if (const sector_t* back = P_Level().segs[sub.firstline + i].backsector) {
            minZ = std::min({minZ, toFloat(back->floorheight), toFloat(back->ceilingheight)});
            maxZ = std::max({maxZ, toFloat(back->floorheight), toFloat(back->ceilingheight)});
        }
    }
    // (A sky ceiling, and its walls' sky, up to the sky's top: drawSeg.)
    if (sector->ceilingpic == R_Data().skyflatnum || real->ceilingpic == R_Data().skyflatnum)
        maxZ = std::max(maxZ, g_frame.skyTop);
    // (Its box in whole units.)
    const platform::Bounds3D bounds{
        static_cast<float>(geometry.minX), static_cast<float>(geometry.minY), minZ - 1,
        static_cast<float>(geometry.maxX), static_cast<float>(geometry.maxY), maxZ + 1};
    {
        const platform::PhaseScope phase(platform::Phase::RoomBounds);
        g_frame.renderer->setBounds(&bounds);
    }
    platform::setPhase(platform::Phase::Rooms);
    g_planeFalloffReady = false;
    {
        WalkScope floors(kPartFloors);
        drawPlane(geometry, sector, false, floorlight);
        drawPlane(geometry, sector, true, ceilinglight);
    }

    WalkScope walls(kPartWalls);
    for (int i = 0; i < sub.numlines; ++i) {
        const seg_t& seg = P_Level().segs[sub.firstline + i];
        // Its sectors as the view sees them (deep water: R_FakeFlat), each
        // worked out once: the front is the subsector's own as a rule.
        platform::setPhase(platform::Phase::WallSectors);
        const sector_t* front = seg.frontsector;
        const sector_t* back = seg.backsector;
        if (P_Rules().boom) {
            static sector_t frontTemp;
            static sector_t backTemp;
            front = front == real
                        ? sector
                        : R_FakeFlat(seg.frontsector, &frontTemp, nullptr, nullptr, false);
            if (back)
                back = R_FakeFlat(seg.backsector, &backTemp, nullptr, nullptr, true);
        }
        float x1;
        float x2;
        const bool occlusion = hwTest() != HwTest::NoOcclusion;
        platform::setPhase(platform::Phase::WallAngle);
        const angle_t to1 = vertexAngle(seg.v1);
        const angle_t to2 = vertexAngle(seg.v2);
        platform::setPhase(platform::Phase::WallSpan);
        if (!columnSpanOf(to1, to2, x1, x2)) {
            // Doom's angle test puts it outside its view, which is narrower
            // than the hardware's: draw it if it reaches the hardware view,
            // without letting it hide anything.
            if (segInView(seg))
                drawSeg(seg, front, back);
            continue;
        }
        if (occlusion && columnsHidden(x1, x2))
            continue;
        // Seen, so the automap shows it: as R_StoreWallRange marks it for
        // the software view, only walls in Doom's view and not hidden.
        // (Written only when not set yet: a line written every frame is
        // memory to write back every frame.)
        platform::setPhase(platform::Phase::Walls);
        if (!(seg.linedef->flags & ML_MAPPED))
            seg.linedef->flags |= ML_MAPPED;
        drawSeg(seg, front, back);
        if (occlusion && (!back || back->ceilingheight <= sector->floorheight ||
                          back->floorheight >= sector->ceilingheight)) {
            platform::setPhase(platform::Phase::WallSpan);
            markColumnsSolid(x1, x2);
        }
        platform::setPhase(platform::Phase::Walls);
    }
    g_frame.renderer->setBounds(nullptr); // things reach beyond the subsector

    // Things, once per sector per frame.
    WalkScope things(kPartThings);
    if (real->validcount != R_ValidCount()) {
        real->validcount = R_ValidCount();
        // (Boom: between the floor and ceiling lights.)
        const int light = P_Rules().boom ? (floorlight + ceilinglight) / 2 : sector->lightlevel;
        const int lightnum = (light >> LIGHTSEGSHIFT) + g_frame.extralight;
        for (const mobj_t* thing = real->thinglist; thing; thing = thing->snext)
            drawSprite(thing, lightnum);
    }
}

// Front to back; nodes whose bounding box lies outside the view are skipped.
// R_PointOnSide's arithmetic on a packed node (P_PackedNodes: its
// partition and children in 24 bytes, read where the 40 of node_t were).
int pointOnSide(fixed_t x, fixed_t y, const PackedNode& node)
{
    if (!node.dx) {
        if (x <= node.x)
            return node.dy > 0;
        return node.dy < 0;
    }
    if (!node.dy) {
        if (y <= node.y)
            return node.dx < 0;
        return node.dx > 0;
    }
    const fixed_t dx = x - node.x;
    const fixed_t dy = y - node.y;
    if ((node.dy ^ node.dx ^ dx ^ dy) & 0x80000000) {
        if ((node.dy ^ dx) & 0x80000000)
            return 1;
        return 0;
    }
    const fixed_t left = FixedMul(node.dy >> FRACBITS, dx);
    const fixed_t right = FixedMul(dy, node.dx >> FRACBITS);
    if (right < left)
        return 0;
    return 1;
}

void drawNode(int num)
{
    const PackedNode* nodes = P_PackedNodes();
    while (!(num & NF_SUBSECTOR)) {
        const PackedNode& node = nodes[num];
        const int side = pointOnSide(R_View().view.x, R_View().view.y, node);
        const bool occlusion = hwTest() != HwTest::NoOcclusion;
        // The near side is always walked (R_RenderBSPNode); only the far side
        // can be hidden behind what the near side drew.
        const NodeBox* boxes = &g_nodeBoxes[static_cast<std::size_t>(num) * 2];
        // (DRAW DISTANCE: nor what lies beyond it.)
        const bool cut = g_frame.drawDistance2 != 0;
        const std::array<fixed_t, 4> nearBox = fixedBox(boxes[side]);
        if (boxVisible(nearBox.data()) && !(cut && beyondDrawDistance(nearBox.data())))
            drawNode(static_cast<int>(node.children[side]));
        const std::array<fixed_t, 4> farBox = fixedBox(boxes[side ^ 1]);
        if (!boxVisible(farBox.data()) || (cut && beyondDrawDistance(farBox.data())) ||
            (occlusion && !boxUnoccluded(farBox.data())))
            return;
        num = static_cast<int>(node.children[side ^ 1]);
    }
    drawSubsector(num == -1 ? 0 : num & ~NF_SUBSECTOR);
}

} // namespace

angle_t viewHalfAngle()
{
    const int width = R_View().scaledviewwidth;
    const int classic = R_View().nonwidewidth;
    if (width == classic || classic <= 0)
        return ANG45;
    constexpr float kTurn = 4294967296.0f / 6.28318530718f; // angle units per radian
    return static_cast<angle_t>(std::atan(static_cast<float>(width) / static_cast<float>(classic)) *
                                kTurn);
}


void initScene()
{
    // PlainFloors colour: the palette's closest to a mid grey.
    const auto* pal = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    int grey = 0;
    int best = INT_MAX;
    for (int i = 0; i < 256; ++i) {
        const int d = std::abs(pal[i * 3] - 120) + std::abs(pal[i * 3 + 1] - 120) +
                      std::abs(pal[i * 3 + 2] - 120);
        if (i != g_key && d < best) {
            best = d;
            grey = i;
        }
    }
    std::memset(g_plainPixels, grey, sizeof(g_plainPixels));
}

void drawScene(player_t* player)
{
    const platform::PhaseScope phase(platform::Phase::Setup);
    platform::Renderer3D* renderer = platform::renderer3d();
    auto& clock = platform::system();
    const std::uint64_t start = clock.microseconds();
    R_SetupFrame(player);
    if (!g_geometryValid || lightGrid() != g_grid)
        buildGeometry();
    startSceneImages();

    const float angle = static_cast<float>(R_View().view.angle) * (6.28318530718f / 4294967296.0f);
    g_frame.renderer = renderer;
    g_frame.gpuLight = renderer->lightsByDistance();
    g_frame.ex = toFloat(R_View().view.x);
    g_frame.ey = toFloat(R_View().view.y);
    g_frame.ez = toFloat(R_View().view.z);
    fixed_t highest = R_View().view.z;
    for (const sector_t& sector : P_Level().sectors)
        highest = std::max(highest, sector.ceilingheight);
    g_frame.skyTop = toFloat(highest) + 1024.0f;
    g_frame.fx = std::cos(angle);
    g_frame.fy = std::sin(angle);
    g_frame.rx = g_frame.fy;
    g_frame.ry = -g_frame.fx;
    g_frame.extralight = R_View().view.extralight;
    g_frame.fixedRemap = R_View().view.fixedcolormap;


    platform::Camera3D camera;
    camera.x = g_frame.ex;
    camera.y = g_frame.ey;
    camera.z = g_frame.ez;
    camera.angle = angle;
    // Doom's 90 degree field of view across the classic screen's width (a
    // widescreen view is wider at the same scale).
    const auto classic = static_cast<float>(R_View().nonwidewidth);
    camera.scaleX = classic / static_cast<float>(R_View().scaledviewwidth);
    // (Its rows: SQUAREPIXELS's 1.2 times as many, Doom's shape.)
    camera.scaleY = SQUAREPIXELS ? 2.0f * toFloat(R_View().yprojection) /
                                       static_cast<float>(R_View().viewheight)
                                 : classic / static_cast<float>(R_View().viewheight);
    g_wide = viewHalfAngle() + ANG45 / 45;
    // (The half angle's tangent is width / ORIGWIDTH: 1 at Doom's own,
    // where the margin stays 1.1 as it was.)
    g_reach = 1.1f * std::max(1.0f, static_cast<float>(R_View().scaledviewwidth) / classic);
    camera.nearZ = 8.0f;
    camera.farZ = 65536.0f;
    // (Its window: the frame's; the backend shows it on its screen.)
    camera.windowX = R_View().framex;
    camera.windowY = R_View().framey;
    camera.windowWidth = R_View().framewidth;
    camera.windowHeight = R_View().frameheight;
    camera.drawAfterRecording = hwTest() == HwTest::GeAfter;
    camera.profile = hwTest() == HwTest::Profile;
    camera.vramTextures = hwTest() != HwTest::NoVram;
    // GRAPHICS: DRAW DISTANCE (a renderer that fades by the distance): the
    // walk stops at it, the fog black by it, from half way.
    const ViewQuality& quality = R_FrameQuality();
    const float distance = renderer->fogsByDistance() ? quality.distance : 0.0f;
    g_frame.drawDistance2 = distance * distance;
    camera.fogNear = distance * 0.5f;
    camera.fogFar = distance;

    g_solid.clear();
    ++g_angleFrame;
    if (g_vertexAngle.size() != static_cast<std::size_t>(P_Level().vertexes.size())) {
        g_vertexAngle.assign(static_cast<std::size_t>(P_Level().vertexes.size()),
                             {0, g_angleFrame - 1});
    }
    renderer->beginScene(camera, g_key);
    if (hwTest() == HwTest::NoDraw)
        g_frame.renderer = &g_nullRenderer;
    // Kept walls and floors: a slot for each section of the level's.
    g_frame.keep = g_frame.gpuLight && g_frame.renderer == renderer && renderer->keepsVertices();
    if (g_frame.keep) {
        g_keptPlanes.resize(g_subsectorGeometry.size() * 2);
        g_keptWalls.resize(static_cast<std::size_t>(P_Level().segs.size()));
    }
    if (hwTest() == HwTest::PlainFloors && !g_plainWritten) {
        renderer->textureWritten({g_plainPixels, 16, 16}, false);
        g_plainWritten = true;
    }
    g_combinedRemaps.clear();
    // The sky has the view's colormap (Boom's 242), not the fixed one.
    g_frame.remap = R_FrameColormap() == R_Data().colormaps ? nullptr : R_FrameColormap();
    g_frame.renderer->setRemap(g_frame.remap);
    // No NetUpdate() while the scene is open (the software renderer polls
    // input mid-frame): it can run menu actions that open a system dialog,
    // which needs the graphics hardware for its own frames.
    g_subsectorsDrawn = 0;
    const std::uint64_t walkStart = clock.microseconds();
    startSkies();
    g_walk = {};
    g_walk.on = hwTest() == HwTest::Profile;
    g_walk.mark = clock.microseconds();
    g_walk.part = kPartTree;
    platform::setPhase(platform::Phase::Tree);
    if (P_Level().nodes.size() == 0)
        drawSubsector(0);
    else
        drawNode(P_Level().nodes.size() - 1);
    if (g_walk.on)
        walkSwitch(kPartSky);
    // (The sky has the view's colormap again.)
    g_frame.renderer->setRemap(
        g_frame.remap = R_FrameColormap() == R_Data().colormaps ? nullptr : R_FrameColormap());
    platform::setPhase(platform::Phase::Sky);
    drawSkies();
    platform::setPhase(platform::Phase::Setup);
    if (g_walk.on)
        walkSwitch(kPartTree);
    const std::uint64_t spritesStart = clock.microseconds();
    platform::setPhase(platform::Phase::Sprites);
    std::stable_sort(
        g_translucent.begin(), g_translucent.end(),
        [](const DeferredSprite& a, const DeferredSprite& b) { return a.depth > b.depth; });
    for (const DeferredSprite& sprite : g_translucent) {
        g_frame.renderer->setRemap(sprite.remap);
        if (g_frame.gpuLight)
            g_frame.renderer->setLight(sprite.light);
        g_frame.renderer->drawPolygon(sprite.texture, Blend3D::Translucent, sprite.vertices, 4);
        if (sprite.hasStrip)
            g_frame.renderer->drawPolygon(sprite.texture, Blend3D::Translucent, sprite.strip, 4);
    }
    g_translucent.clear();
    const std::uint64_t submitStart = clock.microseconds();
    renderer->endScene();
    const std::uint64_t end = clock.microseconds();

    const platform::Renderer3D::Stats drawn = renderer->takeStats();
    HwFrameStats frame;
    frame.setupMicros = static_cast<std::uint32_t>(walkStart - start);
    frame.walkMicros = static_cast<std::uint32_t>(spritesStart - walkStart);
    frame.spritesMicros = static_cast<std::uint32_t>(submitStart - spritesStart);
    frame.submitMicros = static_cast<std::uint32_t>(end - submitStart);
    frame.subsectors = g_subsectorsDrawn;
    frame.polygons = drawn.polygons;
    frame.dropped = drawn.dropped;
    frame.clipped = drawn.clipped;
    frame.vertices = drawn.vertices;
    frame.testMicros = drawn.testMicros;
    frame.clipMicros = drawn.clipMicros;
    frame.emitMicros = drawn.emitMicros;
    frame.sendMicros = drawn.sendMicros;
    frame.batches = drawn.batches;
    frame.vramHits = drawn.vramHits;
    frame.vramCopies = drawn.vramCopies;
    frame.vramMisses = drawn.vramMisses;
    frame.vramCopiedBytes = drawn.vramCopiedBytes;
    frame.vramHeldBytes = drawn.vramHeldBytes;
    for (int i = 0; i < kWalkParts; ++i)
        frame.walkPartMicros[i] = g_walk.micros[i];
    frame.walkSwitches = g_walk.switches;
    PERF_AddHwFrame(frame);
}

void releaseKeptGeometry()
{
    if (!g_keptPlanes.empty() || !g_keptWalls.empty())
        if (platform::Renderer3D* renderer = platform::renderer3d())
            renderer->releaseAllKept();
    std::vector<KeptPlane>().swap(g_keptPlanes);
    std::vector<std::array<KeptWall, kWallSections>>().swap(g_keptWalls);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_wallPoints, g_wallAlong, g_wallColors, g_keptPlanes, g_keptWalls, g_keptScratch);
PER_GAME(g_reach, g_angleFrame, g_plainPixels, g_translucent, g_vertexAngle, g_plainWritten,
         g_planeFalloff, g_solid, g_combinedRemaps, g_subsectorsDrawn, g_planeFalloffReady, g_walk,
         g_wide, g_frame);

} // namespace engine::hw
