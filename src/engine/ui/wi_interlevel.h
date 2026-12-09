// SPDX-License-Identifier: GPL-2.0-or-later
//
// ID24's interlevel lumps (UMAPINFO exitanim / enteranim; Legacy of
// Rust's XWINTER0, XWINTER1): an intermission background with layers of
// animated graphics, each shown when its conditions hold (the map left or
// entered, the maps finished, the screen).

#pragma once

#include <string>
#include <vector>

namespace engine {

struct patch_t;

struct InterlevelCondition
{
    int condition = 0; // see wi_interlevel.cpp
    int param = 0;
};

struct InterlevelFrame
{
    std::string image;
    int type = 0;     // kFrame* bits
    int duration = 0; // tics
    int maxDuration = 0;
};

struct InterlevelAnim
{
    int x = 0;
    int y = 0;
    std::vector<InterlevelFrame> frames;
    std::vector<InterlevelCondition> conditions;
};

struct InterlevelLayer
{
    std::vector<InterlevelAnim> anims;
    std::vector<InterlevelCondition> conditions;
};

struct Interlevel
{
    std::string music;
    std::string background;
    std::vector<InterlevelLayer> layers;
};

// Reads an interlevel lump; false (with a message logged) when it is
// missing or not one.
bool WI_ParseInterlevel(const char* lump, Interlevel& out);

// What the conditions are checked against.
struct InterlevelContext
{
    int map = 0;     // the map left (tally) or entered, from 1
    int episode = 0; // its episode, from 1
    bool entering = false;
    bool didSecret = false;
};

// The animations running on one intermission screen.
class InterlevelAnimation
{
public:
    // The layers' animations whose conditions hold.
    void start(const Interlevel& interlevel, const InterlevelContext& context);
    void clear() { states_.clear(); }
    bool active() const { return !states_.empty(); }
    void tick();
    // Draws on screen 0.
    void draw() const;

private:
    struct State
    {
        const std::vector<InterlevelFrame>* frames = nullptr;
        int x = 0;
        int y = 0;
        std::size_t frame = 0;
        int ticsLeft = 0;
        bool starting = true;
    };
    std::vector<State> states_;
};

} // namespace engine
