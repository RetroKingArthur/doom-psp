// SPDX-License-Identifier: GPL-2.0-or-later
//
// ID24 interlevel animations: see wi_interlevel.h. As the 2024 re-release
// and Woof read them.

#include "ui/wi_interlevel.h"

#include "core/doomdef.h"
#include "core/m_json.h"
#include "core/m_random.h"
#include "core/z_zone.h"
#include "game/g_game.h"
#include "game/g_mapinfo.h"
#include "render/v_video.h"
#include "sys/i_system.h"
#include "wad/w_wad.h"

#include <algorithm>

namespace engine {

namespace {

// Conditions (ID24 numbering).
enum : int
{
    kCondNone,
    kCondMapNumGreater, // the map's number is past param
    kCondMapNumEqual,   // the map's number is param
    kCondMapVisited,    // map param was finished
    kCondMapNotSecret,  // the map is not a secret one
    kCondSecretVisited, // a secret map was visited
    kCondTally,         // the stats screen
    kCondIsEntering,    // the "entering" screen
};

// Frame types.
constexpr int kFrameInfinite = 0x0001;
constexpr int kFrameFixedDuration = 0x0002;
constexpr int kFrameRandomDuration = 0x0004;
constexpr int kFrameRandomStart = 0x1000;

std::vector<InterlevelCondition> readConditions(const JsonValue& list)
{
    std::vector<InterlevelCondition> out;
    out.reserve(list.array.size());
    for (const JsonValue& c : list.array)
        out.push_back({static_cast<int>(c.numberOr("condition", 0)),
                       static_cast<int>(c.numberOr("param", 0))});
    return out;
}

bool holds(const std::vector<InterlevelCondition>& conditions, const InterlevelContext& at)
{
    for (const InterlevelCondition& c : conditions) {
        bool ok = true;
        switch (c.condition) {
        case kCondMapNumGreater:
            ok = at.map > c.param;
            break;
        case kCondMapNumEqual:
            ok = at.map == c.param;
            break;
        case kCondMapVisited:
            ok = G_MapVisited(c.param);
            break;
        case kCondMapNotSecret:
            ok = !G_IsSecretMap(at.episode, at.map);
            break;
        case kCondSecretVisited:
            ok = at.didSecret;
            break;
        case kCondTally:
            ok = !at.entering;
            break;
        case kCondIsEntering:
            ok = at.entering;
            break;
        default:
            break;
        }
        if (!ok)
            return false;
    }
    return true;
}

// A graphic by name: anywhere, else among the sprites (TNT1A0, a blank).
patch_t* image(const std::string& name)
{
    int lump = W_CheckNumForNameIn(name.c_str(), kNsGlobal);
    if (lump < 0)
        lump = W_CheckNumForName(name.c_str());
    return lump < 0 ? nullptr : W_CacheLumpNumAs<patch_t>(lump, PU_CACHE);
}

} // namespace

bool WI_ParseInterlevel(const char* lumpName, Interlevel& out)
{
    out = Interlevel{};
    const int lump = W_CheckNumForName(lumpName);
    if (lump < 0)
        return false;
    std::vector<char> text(static_cast<std::size_t>(W_LumpLength(lump)));
    W_ReadLump(lump, text.data());
    JsonValue root;
    std::string error;
    if (!M_ParseJson(text.data(), text.size(), root, error) ||
        root.stringOr("type") != "interlevel") {
        I_Printf("%.8s: not an interlevel lump %s\n", lumpName, error.c_str());
        return false;
    }
    const JsonValue& data = root["data"];
    out.music = data.stringOr("music");
    out.background = data.stringOr("backgroundimage");
    for (const JsonValue& l : data["layers"].array) {
        InterlevelLayer layer;
        layer.conditions = readConditions(l["conditions"]);
        for (const JsonValue& a : l["anims"].array) {
            InterlevelAnim anim;
            anim.x = static_cast<int>(a.numberOr("x", 0));
            anim.y = static_cast<int>(a.numberOr("y", 0));
            anim.conditions = readConditions(a["conditions"]);
            for (const JsonValue& f : a["frames"].array) {
                InterlevelFrame frame;
                frame.image = f.stringOr("image");
                frame.type = static_cast<int>(f.numberOr("type", 0));
                frame.duration = static_cast<int>(f.numberOr("duration", 0) * TICRATE);
                frame.maxDuration = static_cast<int>(f.numberOr("maxduration", 0) * TICRATE);
                anim.frames.push_back(frame);
            }
            if (!anim.frames.empty())
                layer.anims.push_back(std::move(anim));
        }
        out.layers.push_back(std::move(layer));
    }
    return true;
}

void InterlevelAnimation::start(const Interlevel& interlevel, const InterlevelContext& context)
{
    states_.clear();
    for (const InterlevelLayer& layer : interlevel.layers) {
        if (!holds(layer.conditions, context))
            continue;
        for (const InterlevelAnim& anim : layer.anims)
            if (holds(anim.conditions, context)) {
                State state;
                state.frames = &anim.frames;
                state.x = anim.x;
                state.y = anim.y;
                states_.push_back(state);
            }
    }
}

void InterlevelAnimation::tick()
{
    for (State& s : states_) {
        const InterlevelFrame* frame = &(*s.frames)[s.frame];
        if (frame->type & kFrameInfinite)
            continue;
        if (s.ticsLeft == 0) {
            if (!s.starting) {
                if (++s.frame == s.frames->size())
                    s.frame = 0;
                frame = &(*s.frames)[s.frame];
            }
            int tics = 1;
            switch (frame->type) {
            case kFrameRandomStart:
                if (s.starting && frame->duration > 0) {
                    tics = M_Random() % frame->duration;
                    break;
                }
                tics = frame->duration;
                break;
            case kFrameFixedDuration:
                tics = frame->duration;
                break;
            case kFrameRandomDuration:
                tics = frame->maxDuration > 0 ? M_Random() % frame->maxDuration : 0;
                tics = std::clamp(tics, frame->duration,
                                  std::max(frame->duration, frame->maxDuration));
                break;
            default:
                break;
            }
            s.ticsLeft = std::max(tics, 1);
        }
        --s.ticsLeft;
        s.starting = false;
    }
}

void InterlevelAnimation::draw() const
{
    for (const State& s : states_)
        if (patch_t* p = image((*s.frames)[s.frame].image))
            V_DrawPatch(s.x, s.y, 0, p);
}

} // namespace engine
