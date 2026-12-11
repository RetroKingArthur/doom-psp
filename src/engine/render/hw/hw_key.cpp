// SPDX-License-Identifier: GPL-2.0-or-later
#include "render/hw/hw_key.h"
#include "core/per_game.h"

#include "render/r_internal.h"
#include "render/r_local.h"
#include "render/v_video.h"
#include "core/z_zone.h"
#include "wad/w_wad.h"

#include <algorithm>
#include <climits>
#include <utility>
#include <vector>

namespace engine::hw {

int g_key = 0;
int g_shade = 1;
byte g_keyRemap[256];
int g_black = 0;

namespace {

// Offsets in `colormaps` holding the key or the shade, and which.
std::vector<std::pair<int, byte>> g_colormapKeyEntries;
bool g_hudPrepared = false;

} // namespace

void chooseTransparentIndex()
{
    const auto* pal = W_CacheLumpNameAs<const byte>("PLAYPAL", PU_CACHE);
    // The index whose colour has the nearest twin, leaving out `taken`.
    auto nearestPair = [pal](const std::vector<int>& taken, int& index, int& twin) {
        auto isTaken = [&taken](int i) {
            return std::find(taken.begin(), taken.end(), i) != taken.end();
        };
        long bestDistance = LONG_MAX;
        for (int i = 0; i < 256; ++i) {
            if (isTaken(i))
                continue;
            for (int j = 0; j < 256; ++j) {
                if (i == j || isTaken(j))
                    continue;
                const long dr = pal[i * 3] - pal[j * 3];
                const long dg = pal[i * 3 + 1] - pal[j * 3 + 1];
                const long db = pal[i * 3 + 2] - pal[j * 3 + 2];
                const long d = dr * dr + dg * dg + db * db;
                if (d < bestDistance) {
                    bestDistance = d;
                    index = i;
                    twin = j;
                }
            }
        }
    };
    int key = 0;
    int twin = 1;
    nearestPair({}, key, twin);
    int shade = 2;
    int shadeTwin = 3;
    nearestPair({key, twin}, shade, shadeTwin);
    g_key = key;
    g_shade = shade;
    int darkest = INT_MAX;
    for (int i = 0; i < 256; ++i) {
        const int sum = pal[i * 3] + pal[i * 3 + 1] + pal[i * 3 + 2];
        if (sum < darkest && i != key && i != shade) {
            darkest = sum;
            g_black = i;
        }
    }
    for (int i = 0; i < 256; ++i)
        g_keyRemap[i] = static_cast<byte>(i);
    g_keyRemap[key] = static_cast<byte>(twin);
    g_keyRemap[shade] = static_cast<byte>(shadeTwin);

    g_colormapKeyEntries.clear();
    const int length = W_LumpLength(W_GetNumForName("COLORMAP"));
    for (int i = 0; i < length; ++i)
        if (R_Data().colormaps[i] == key || R_Data().colormaps[i] == shade)
            g_colormapKeyEntries.emplace_back(i, R_Data().colormaps[i]);
}

// The weapon sprites are drawn through the colormaps; patching their key
// entries keeps the key out of the HUD frame.
void prepareHud(bool hardware)
{
    if (hardware == g_hudPrepared)
        return;
    g_hudPrepared = hardware;
    for (const auto& [offset, index] : g_colormapKeyEntries)
        R_Data().colormaps[offset] = hardware ? g_keyRemap[index] : index;
    V_SetPatchRemap(hardware ? g_keyRemap : nullptr);
}

// A game's, gone with it (core/per_game.h).
PER_GAME(g_keyRemap, g_hudPrepared, g_colormapKeyEntries, g_key, g_black, g_shade);

} // namespace engine::hw
