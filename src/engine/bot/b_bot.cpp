// SPDX-License-Identifier: GPL-2.0-or-later
//
// Bots (b_bot.h). Phase 1, in deathmatch: a bot walks paths over the map's
// grid (b_nav) to the item most worth the walk (a weapon it lacks, health
// when hurt, armour, ammo for what it holds), else to the nearest enemy,
// else somewhere, opening doors and lowering lifts on the way (USE); an
// enemy in sight (a player, else a monster) is turned to (at most a
// skill's turn a tic), fired at with the weapon best at that distance and
// circled; stuck, it tries USE and a sidestep, then another goal; dead, USE
// respawns it. It only reads the game: what it does is its ticcmd.
#include "bot/b_bot.h"
#include "core/per_game.h"

#include "bot/b_nav.h"
#include "core/d_items.h"
#include "core/doomdef.h"
#include "core/doomstat.h"
#include "core/info.h"
#include "core/m_argv.h"
#include "core/tables.h"
#include "game/g_game.h"
#include "game/g_session.h"
#include "platform/Platform.h"
#include "play/p_local.h"
#include "play/p_play.h"
#include "render/r_main.h"
#include "sys/i_system.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace engine {

namespace {

constexpr int kThinkEvery = TICRATE;     // a new goal at most this often
constexpr int kChaseReplan = TICRATE;    // an enemy's moved: a new path
constexpr int kStuckCheck = TICRATE / 2; // how often moving is checked
constexpr fixed_t kReached = 20 * FRACUNIT;
constexpr int kLookAhead = 5;             // path points skipped when straight
constexpr int kForgetItem = 10 * TICRATE; // an item not reached: left this long

struct Bot
{
    bool active = false;
    std::string name;
    int skill = 2;    // 0 EASY .. 4 NIGHTMARE
    std::string icon; // (a PNG's path under the data directory; empty: none)
    int deadTics = 0;
    int clock = 0;
    std::uint32_t rng = 1;

    std::vector<NavPoint> path;
    std::size_t next = 0;
    enum class Goal
    {
        None,
        Item,
        Enemy,
        Roam
    } goal = Goal::None;
    NavPoint goalAt;
    const void* goalItem = nullptr; // (compared only, never read)
    int goalBy = 0;                 // the clock it should be reached by
    // The goal a path is being looked for to (b_nav, over some tics).
    bool asked = false;
    Goal askedGoal = Goal::None;
    NavPoint askedAt;
    const void* askedItem = nullptr;
    int thinkAt = 0;
    int replanAt = 0;

    struct Forgotten // an item not reached, left a while
    {
        const void* item = nullptr;
        int until = 0;
    };
    std::array<Forgotten, 8> forgotten{};
    unsigned nextForgotten = 0;

    fixed_t checkX = 0;
    fixed_t checkY = 0;
    int checkAt = 0;
    int stuck = 0;        // checks in a row without moving
    int unstickUntil = 0; // sidestepping, USE pressed

    int strafe = 1; // in a fight: to the right (1) or left (-1)
    int strafeUntil = 0;

    // The enemy it last saw (compared only), when, and till when it is
    // still taking it in (its reaction).
    const void* seen = nullptr;
    int seenAt = -1000;
    int reactUntil = 0;
    // How far off its aim is now (an angle, either way), till when.
    int aimError = 0;
    int aimErrorUntil = 0;
    // A projectile coming at it (compared only), whether it dodges it, and
    // the dodge: which way, till when.
    const void* incoming = nullptr;
    bool dodges = false;
    angle_t dodgeHeading = 0;
    int dodgeUntil = 0;
};

Bot g_bots[MAXPLAYERS];

// Cells a tic's path searches look at, all bots' (some 4 ms on a PSP).
constexpr int kSearchBudget = 600;
int g_searchedTic = -1;

// What the bots' thinking costs (a log line a minute of play, with the
// frags so far): microseconds over the tics, the worst tic.
struct Cost
{
    int tic = -1;
    std::uint64_t thisTic = 0;
    std::uint64_t total = 0;
    std::uint64_t worst = 0;
    int tics = 0;
    bool skip = false; // this tic not counted
} g_cost;

void countCost(int tic, std::uint64_t micros)
{
    Cost& c = g_cost;
    if (tic != c.tic) {
        if (c.tic >= 0 && c.skip) {
            c.skip = false;
        } else if (c.tic >= 0) {
            c.total += c.thisTic;
            c.worst = std::max(c.worst, c.thisTic);
            if (++c.tics == 60 * TICRATE) {
                std::string frags;
                for (int i = 0; i < MAXPLAYERS; ++i) {
                    if (!G_Session().playeringame[i])
                        continue;
                    int count = 0; // (the game's: others killed, less its own deaths)
                    for (int j = 0; j < MAXPLAYERS; ++j)
                        count += j == i ? -players[i].frags[j] : players[i].frags[j];
                    frags += " " + std::string(g_bots[i].active ? g_bots[i].name : "PLAYER") + " " +
                             std::to_string(count);
                }
                I_Printf("bots: thinking took %.2f ms a tic, %.2f at worst; frags:%s\n",
                         static_cast<double>(c.total) / c.tics / 1000.0,
                         static_cast<double>(c.worst) / 1000.0, frags.c_str());
                c.total = c.worst = 0;
                c.tics = 0;
            }
        }
        c.tic = tic;
        c.thisTic = 0;
    }
    c.thisTic += micros;
}
// The skill of the bot thinking now (set as its tic's thinking starts).
int g_skill = 2; // 0 easy .. 4 nightmare
bool g_any = false;

// How a bot plays at each BOT SKILL (EASY .. NIGHTMARE), after the ZDoom
// "Cajun" bots' reaction and aim: how long it takes to react to an enemy
// it has just seen; how far off its aim wanders (degrees, either way, a new
// error every half second or so); how far to each side it sees (180: all
// around; an enemy that hurts it is seen wherever it is); how often it
// sidesteps a projectile coming at it (percent); whether it aims ahead of a
// moving enemy with a slow weapon (rockets, plasma); how far it turns in a
// tic (angleturn units, <<16 the angle: a person's slow turn to a fast
// one).
struct Skill
{
    int reactTics;
    int aimErrorDegrees;
    int viewDegrees;
    int dodgePercent;
    bool leads;
    int turn;
};
constexpr Skill kSkills[5] = {
    {25, 12, 90, 0, false, 320},  // EASY
    {18, 8, 90, 30, false, 480},  // NORMAL
    {12, 5, 120, 60, false, 640}, // HARD
    {7, 3, 180, 85, false, 960},  // VERY HARD
    {3, 1, 180, 100, true, 1280}, // NIGHTMARE
};

const Skill& skill()
{
    return kSkills[g_skill];
}
// Close enough to fire: the angle between where it looks and where it aims.
constexpr angle_t kFireCone = ANG45 / 45 * 6; // (6 degrees)

std::uint32_t random(Bot& bot)
{
    bot.rng ^= bot.rng << 13;
    bot.rng ^= bot.rng >> 17;
    bot.rng ^= bot.rng << 5;
    return bot.rng;
}

fixed_t distance(const mobj_t* mo, fixed_t x, fixed_t y)
{
    return P_AproxDistance(x - mo->x, y - mo->y);
}

// Whether a player sees something: within its view (its skill's; one that
// hurt it just now anywhere) and nothing in the way.
bool sees(const player_t& p, const mobj_t* other)
{
    const mobj_t* self = p.mo;
    const bool hurtBy = p.attacker == other && p.damagecount > 0;
    if (skill().viewDegrees < 180 && !hurtBy) {
        const auto off =
            static_cast<int>(R_PointToAngle2(self->x, self->y, other->x, other->y) - self->angle);
        const auto away = static_cast<angle_t>(off < 0 ? -off : off);
        if (away > ANG45 / 45 * static_cast<angle_t>(skill().viewDegrees))
            return false;
    }
    // (P_CheckSight only marks lines with a new validcount: the game's own
    // checks start their searches with one of theirs.)
    return P_CheckSight(const_cast<mobj_t*>(self), const_cast<mobj_t*>(other)) != 0;
}

// The nearest monster this one sees, alive, not too far (null: none). The
// three nearest are looked at, no more.
const mobj_t* nearestMonster(const player_t& p)
{
    const mobj_t* self = p.mo;
    constexpr fixed_t kFar = 1536 * FRACUNIT;
    const mobj_t* nearest[3] = {};
    fixed_t dists[3] = {};
    for (const mobj_t* mo : P_Mobjs()) {
        if (!(mo->flags & MF_COUNTKILL) || mo->health <= 0 || mo->player)
            continue;
        fixed_t dist = P_AproxDistance(mo->x - self->x, mo->y - self->y);
        if (dist > kFar)
            continue;
        for (int i = 0; i < 3; ++i)
            if (!nearest[i] || dist < dists[i]) {
                std::swap(nearest[i], mo);
                std::swap(dists[i], dist);
                if (!mo)
                    break;
            }
    }
    for (const mobj_t* mo : nearest)
        if (mo && sees(p, mo))
            return mo;
    return nullptr;
}

// The other player nearest (that this one sees, with `inSight`), alive
// (null: none).
const mobj_t* nearestEnemy(int slot, bool inSight)
{
    const mobj_t* self = players[slot].mo;
    const mobj_t* best = nullptr;
    fixed_t bestDist = 0;
    for (int i = 0; i < MAXPLAYERS; ++i) {
        if (i == slot || !G_Session().playeringame[i])
            continue;
        const mobj_t* other = players[i].mo;
        if (!other || other->health <= 0)
            continue;
        const fixed_t dist = P_AproxDistance(other->x - self->x, other->y - self->y);
        if (best && dist >= bestDist)
            continue;
        if (inSight && !sees(players[slot], other))
            continue;
        best = other;
        bestDist = dist;
    }
    return best;
}

bool owns(const player_t& p, weapontype_t w)
{
    return p.weaponowned[w] != 0;
}

bool hasAmmoFor(const player_t& p, weapontype_t w)
{
    const ammotype_t ammo = weaponinfo[w].ammo;
    if (ammo == am_noammo)
        return true;
    const int need = w == wp_bfg ? 40 : w == wp_supershotgun ? 2 : 1;
    return p.ammo[ammo] >= need;
}

// What an item is worth to this player now (0: nothing, or it can't take
// it).
int worth(const player_t& p, const mobj_t* item)
{
    const bool weaponsStay = G_Session().deathmatch == 1;
    auto weapon = [&](weapontype_t w, int value) {
        if (!owns(p, w))
            return value;
        return weaponsStay ? 0 : 8; // (its ammo)
    };
    auto ammoFor = [&](ammotype_t a, int value) {
        bool used = a == am_clip;
        for (int w = 0; w < NUMWEAPONS; ++w)
            used |= weaponinfo[w].ammo == a && owns(p, static_cast<weapontype_t>(w));
        return used && p.ammo[a] < p.maxammo[a] ? value : 0;
    };
    const int health = p.mo ? p.mo->health : p.health;
    switch (item->sprite) {
    case SPR_SHOT:
        return weapon(wp_shotgun, owns(p, wp_supershotgun) ? 10 : 60);
    case SPR_SGN2:
        return weapon(wp_supershotgun, 80);
    case SPR_MGUN:
        return weapon(wp_chaingun, 70);
    case SPR_LAUN:
        return weapon(wp_missile, 75);
    case SPR_PLAS:
        return weapon(wp_plasma, 85);
    case SPR_BFUG:
        return weapon(wp_bfg, 90);
    case SPR_CSAW:
        return weapon(wp_chainsaw, 30);
    case SPR_STIM:
        return health < 100 ? 10 + (100 - health) / 4 : 0;
    case SPR_MEDI:
        return health < 100 ? 20 + (100 - health) / 2 : 0;
    case SPR_BON1:
        return health < 200 ? 3 : 0;
    case SPR_SOUL:
        return 60;
    case SPR_MEGA:
        return 80;
    case SPR_ARM1:
        return p.armorpoints < 100 ? 25 : 0;
    case SPR_ARM2:
        return p.armorpoints < 200 ? 50 : 0;
    case SPR_BON2:
        return p.armorpoints < 200 ? 3 : 0;
    case SPR_PINV:
        return 70;
    case SPR_PINS:
        return 50;
    case SPR_PSTR:
        return 30;
    case SPR_CLIP:
        return ammoFor(am_clip, 8);
    case SPR_AMMO:
        return ammoFor(am_clip, 15);
    case SPR_SHEL:
        return ammoFor(am_shell, 10);
    case SPR_SBOX:
        return ammoFor(am_shell, 20);
    case SPR_ROCK:
        return ammoFor(am_misl, 10);
    case SPR_BROK:
        return ammoFor(am_misl, 20);
    case SPR_CELL:
        return ammoFor(am_cell, 10);
    case SPR_CELP:
        return ammoFor(am_cell, 20);
    case SPR_BPAK:
        return 25;
    default:
        return 0;
    }
}

// The weapon best at this distance, of those held with ammo.
weapontype_t bestWeapon(const player_t& p, fixed_t dist)
{
    const bool close = dist < 160 * FRACUNIT;
    static const weapontype_t kClose[] = {wp_supershotgun, wp_shotgun, wp_chaingun, wp_plasma,
                                          wp_chainsaw,     wp_pistol,  wp_fist};
    static const weapontype_t kFar[] = {wp_bfg,      wp_plasma,       wp_missile,
                                        wp_chaingun, wp_supershotgun, wp_shotgun,
                                        wp_pistol,   wp_chainsaw,     wp_fist};
    const weapontype_t* list = close ? kClose : kFar;
    const int count = close ? 7 : 9;
    for (int i = 0; i < count; ++i) {
        const weapontype_t w = list[i];
        if (!owns(p, w) || !hasAmmoFor(p, w))
            continue;
        if (w == wp_supershotgun && dist > 500 * FRACUNIT)
            continue; // (too spread)
        if (w == wp_bfg && dist < 256 * FRACUNIT)
            continue;
        return w;
    }
    return p.readyweapon;
}

// The number a weapon change asks for (the super shotgun is the shotgun's,
// the chainsaw the fist's: the game picks them when held).
int weaponSlot(weapontype_t w)
{
    if (w == wp_supershotgun)
        return wp_shotgun;
    if (w == wp_chainsaw)
        return wp_fist;
    return w;
}

// Turns towards an angle, at most a skill's turn; the angle it then faces.
angle_t turnTowards(const mobj_t* mo, angle_t want, ticcmd_t* cmd)
{
    const auto delta = static_cast<int>(want - mo->angle); // (wraps: the shorter way)
    const int maxTurn = skill().turn;
    const int turn = std::clamp(delta >> 16, -maxTurn, maxTurn);
    cmd->angleturn = static_cast<short>(turn);
    return mo->angle + (static_cast<angle_t>(turn) << 16);
}

// Moves towards an angle (the world's), facing another: forward and
// sideways.
void moveTowards(angle_t facing, angle_t heading, ticcmd_t* cmd)
{
    const int run = g_skill >= 1 ? 1 : 0;
    const int forward = run ? 50 : 25;
    const int side = run ? 40 : 24;
    const angle_t rel = heading - facing;
    const fixed_t c = finecosine[rel >> ANGLETOFINESHIFT];
    const fixed_t s = finesine[rel >> ANGLETOFINESHIFT];
    cmd->forwardmove = static_cast<char>(
        std::clamp(FixedMul(c, forward * FRACUNIT) >> FRACBITS, -forward, forward));
    // (sidemove > 0: to the right; a positive angle is to the left)
    cmd->sidemove =
        static_cast<char>(std::clamp(-(FixedMul(s, side * FRACUNIT) >> FRACBITS), -side, side));
}

bool isForgotten(const Bot& bot, const void* item)
{
    for (const Bot::Forgotten& f : bot.forgotten)
        if (f.item == item && bot.clock < f.until)
            return true;
    return false;
}

void forget(Bot& bot, const void* item)
{
    if (!item)
        return;
    Bot::Forgotten& f = bot.forgotten[bot.nextForgotten++ % bot.forgotten.size()];
    f.item = item;
    f.until = bot.clock + kForgetItem;
}

// A new level: the bot's path, goal and memory of the last one dropped (its
// name, skill and random numbers kept).
void newLevel(Bot& bot)
{
    // (Who it is stays: its name, skill and icon.)
    Bot fresh;
    fresh.active = bot.active;
    fresh.name = bot.name;
    fresh.skill = bot.skill;
    fresh.icon = bot.icon;
    fresh.rng = bot.rng;
    fresh.clock = bot.clock;
    bot = std::move(fresh);
}

// A path asked for to a goal (followed once found; the path being walked
// kept till then).
void ask(int slot, Bot& bot, Bot::Goal goal, NavPoint at, const void* item)
{
    const mobj_t* mo = players[slot].mo;
    NAV_Request(slot, mo->x, mo->y, at.x, at.y);
    bot.asked = true;
    bot.askedGoal = goal;
    bot.askedAt = at;
    bot.askedItem = item;
}

// The path asked for, if found: followed (an item or enemy not reached:
// that item left a while, another goal looked for at once).
void collect(int slot, Bot& bot)
{
    if (!bot.asked)
        return;
    std::vector<NavPoint> path;
    const NavResult result = NAV_Poll(slot, path);
    if (result == NavResult::Pending)
        return;
    bot.asked = false;
    const bool usable = result == NavResult::Reached ||
                        (result == NavResult::Partial && bot.askedGoal == Bot::Goal::Roam);
    if (!usable || path.empty()) {
        forget(bot, bot.askedItem); // (not reachable now: a key door, a ledge)
        bot.thinkAt = bot.clock;
        return;
    }
    bot.path.swap(path);
    bot.next = 0;
    bot.goal = bot.askedGoal;
    bot.goalAt = bot.askedAt;
    bot.goalItem = bot.askedItem;
    // (A cell is some 4 tics' run; past that and as long again, it is not
    // being reached.)
    bot.goalBy = bot.clock + 3 * TICRATE + static_cast<int>(bot.path.size()) * 8;
}

// A new goal: the item most worth the walk (the one gone for kept unless
// another is much better), else the nearest enemy, else somewhere.
void think(int slot, Bot& bot)
{
    const player_t& p = players[slot];
    const mobj_t* mo = p.mo;
    const mobj_t* bestItem = nullptr;
    std::int64_t bestScore = 0;
    const mobj_t* current = nullptr;
    std::int64_t currentScore = 0;
    for (const mobj_t* item : P_Mobjs()) {
        if (!(item->flags & MF_SPECIAL) || isForgotten(bot, item))
            continue;
        const int value = worth(p, item);
        if (value <= 0)
            continue;
        const fixed_t dist = distance(mo, item->x, item->y);
        if (dist > 3072 * FRACUNIT)
            continue;
        // Worth over distance (a 256-unit walk halves a value).
        const std::int64_t score =
            static_cast<std::int64_t>(value) * 1024 / (256 + (dist >> FRACBITS));
        if (item == bot.goalItem && bot.goal == Bot::Goal::Item) {
            current = item;
            currentScore = score;
        }
        if (score > bestScore) {
            bestScore = score;
            bestItem = item;
        }
    }
    if (current && bestScore < currentScore * 3 / 2) {
        bot.goalAt = {current->x, current->y}; // (still the one: walked on)
        return;
    }
    if (bestItem) {
        ask(slot, bot, Bot::Goal::Item, {bestItem->x, bestItem->y}, bestItem);
        return;
    }
    if (const mobj_t* enemy = nearestEnemy(slot, false)) {
        bot.replanAt = bot.clock + kChaseReplan;
        ask(slot, bot, Bot::Goal::Enemy, {enemy->x, enemy->y}, nullptr);
        return;
    }
    NavPoint somewhere;
    if (NAV_SomeCell(random(bot), somewhere))
        ask(slot, bot, Bot::Goal::Roam, somewhere, nullptr);
}

// Along the path: the point to walk to now (false: none, the goal reached).
bool nextPoint(Bot& bot, const mobj_t* mo, NavPoint& point)
{
    while (bot.next < bot.path.size()) {
        const NavPoint& at = bot.path[bot.next];
        const fixed_t dist = distance(mo, at.x, at.y);
        if (at.teleport && bot.next + 1 < bot.path.size()) {
            // The point past a teleporter's line: teleported, the player is
            // nearer the point after it, where it arrives, than this one (on
            // from there; a fight since may have moved it some way); at this
            // point and not teleported, the path is no good.
            const NavPoint& after = bot.path[bot.next + 1];
            const fixed_t there = distance(mo, after.x, after.y);
            if (there < dist) {
                ++bot.next;
                continue;
            }
            if (dist < kReached / 2) {
                bot.path.clear();
                return false;
            }
            break;
        }
        if (dist >= kReached)
            break;
        ++bot.next;
    }
    if (bot.next >= bot.path.size())
        return false;
    // Straight on past the corners there are none of (not past a
    // teleporter's line).
    if ((bot.clock & 3) == 0 && !bot.path[bot.next].teleport) {
        std::size_t last = std::min(bot.path.size() - 1, bot.next + kLookAhead);
        for (std::size_t j = bot.next + 1; j <= last; ++j)
            if (bot.path[j].teleport) {
                last = j - 1;
                break;
            }
        for (std::size_t j = last; j > bot.next; --j)
            if (NAV_StraightWalk(mo->x, mo->y, bot.path[j].x, bot.path[j].y)) {
                bot.next = j;
                break;
            }
    }
    point = bot.path[bot.next];
    return true;
}

// Not moving while it means to: USE (a door, a switch) and a sidestep,
// then a new goal.
bool checkStuck(Bot& bot, const mobj_t* mo, ticcmd_t* cmd, angle_t facing)
{
    if (bot.clock >= bot.checkAt) {
        const bool moving = cmd->forwardmove != 0 || cmd->sidemove != 0;
        if (moving && distance(mo, bot.checkX, bot.checkY) < 8 * FRACUNIT) {
            if (++bot.stuck >= 2) {
                bot.unstickUntil = bot.clock + TICRATE / 2;
                bot.strafe = (random(bot) & 1) ? 1 : -1;
            }
            if (bot.stuck >= 4) {
                bot.thinkAt = 0; // (another goal)
                forget(bot, bot.goalItem);
                bot.stuck = 0;
            }
        } else {
            bot.stuck = 0;
        }
        bot.checkX = mo->x;
        bot.checkY = mo->y;
        bot.checkAt = bot.clock + kStuckCheck;
    }
    if (bot.clock < bot.unstickUntil) {
        if (bot.clock & 4)
            cmd->buttons |= BT_USE;
        moveTowards(facing, facing + (bot.strafe > 0 ? ANG270 : ANG90), cmd);
        if (bot.clock & 8)
            cmd->forwardmove = static_cast<char>(-cmd->sidemove / 2);
        return true;
    }
    return false;
}

// How fast a weapon's shot flies (map units a tic; 0: at once).
int projectileSpeed(weapontype_t w)
{
    switch (w) {
    case wp_missile:
        return 20;
    case wp_plasma:
    case wp_bfg:
        return 25;
    default:
        return 0;
    }
}

// A projectile flying at this player (not its own): sidestepped, as often
// as its skill dodges (decided once a projectile), across its flight, away
// from its line. True while dodging (the move made).
bool dodge(Bot& bot, const mobj_t* mo, angle_t facing, ticcmd_t* cmd)
{
    if (bot.clock < bot.dodgeUntil) {
        moveTowards(facing, bot.dodgeHeading, cmd);
        return true;
    }
    // (Looked for every other tic: a projectile flies some 20 units a
    // tic, 512 away is 25 tics off.)
    if (skill().dodgePercent == 0 || (bot.clock & 1))
        return false;
    constexpr fixed_t kNear = 512 * FRACUNIT;
    for (const mobj_t* missile : P_Mobjs()) {
        if (!(missile->flags & MF_MISSILE) || missile->target == mo ||
            (missile->momx == 0 && missile->momy == 0))
            continue;
        const fixed_t dx = mo->x - missile->x;
        const fixed_t dy = mo->y - missile->y;
        if (std::abs(dx) > kNear || std::abs(dy) > kNear)
            continue;
        // Coming this way, and passing within a body's width.
        const std::int64_t vx = missile->momx >> 8;
        const std::int64_t vy = missile->momy >> 8;
        const std::int64_t ahead = vx * (dx >> 8) + vy * (dy >> 8);
        if (ahead <= 0)
            continue;
        const std::int64_t cross = vx * (dy >> 8) - vy * (dx >> 8);
        const std::int64_t speed2 = vx * vx + vy * vy;
        const std::int64_t miss = (mo->radius + missile->radius + 8 * FRACUNIT) >> 8;
        if (cross * cross > miss * miss * speed2)
            continue;
        if (missile != bot.incoming) {
            bot.incoming = missile;
            bot.dodges = static_cast<int>(random(bot) % 100) < skill().dodgePercent;
        }
        if (!bot.dodges)
            return false;
        // Across the flight, to the side the player is already on.
        const angle_t flight = R_PointToAngle2(0, 0, missile->momx, missile->momy);
        bot.dodgeHeading = flight + (cross >= 0 ? ANG90 : ANG270);
        bot.dodgeUntil = bot.clock + TICRATE / 3;
        moveTowards(facing, bot.dodgeHeading, cmd);
        return true;
    }
    return false;
}

void fight(int slot, Bot& bot, const mobj_t* enemy, ticcmd_t* cmd)
{
    const player_t& p = players[slot];
    const mobj_t* mo = p.mo;
    const fixed_t dist = distance(mo, enemy->x, enemy->y);
    const angle_t want = R_PointToAngle2(mo->x, mo->y, enemy->x, enemy->y);
    // Where it aims: the enemy (ahead of it, with a slow weapon, at the
    // best skill), off by its skill's error.
    fixed_t aimX = enemy->x;
    fixed_t aimY = enemy->y;
    if (const int speed = projectileSpeed(p.readyweapon); speed > 0 && skill().leads) {
        const int tics = (dist >> FRACBITS) / speed;
        aimX += enemy->momx * tics;
        aimY += enemy->momy * tics;
    }
    if (bot.clock >= bot.aimErrorUntil) {
        const int most = skill().aimErrorDegrees;
        bot.aimError =
            static_cast<int>(random(bot) % static_cast<std::uint32_t>(2 * most + 1)) - most;
        bot.aimErrorUntil = bot.clock + TICRATE / 3 + static_cast<int>(random(bot) % (TICRATE / 3));
    }
    const angle_t aim = R_PointToAngle2(mo->x, mo->y, aimX, aimY) +
                        static_cast<angle_t>(bot.aimError) * (ANG45 / 45);
    const angle_t facing = turnTowards(mo, aim, cmd);
    const auto off = static_cast<int>(aim - facing);
    if (static_cast<angle_t>(off < 0 ? -off : off) < kFireCone)
        cmd->buttons |= BT_ATTACK;

    const weapontype_t w = bestWeapon(p, dist);
    if (w != p.readyweapon && p.pendingweapon == wp_nochange) {
        cmd->buttons |= BT_CHANGE;
        cmd->buttons |= static_cast<byte>(weaponSlot(w) << BT_WEAPONSHIFT);
    }

    // Circle it: sideways, now and then the other way; nearer when far or
    // with a melee weapon, back when too near for what it holds.
    if (bot.clock >= bot.strafeUntil) {
        bot.strafe = (random(bot) & 1) ? 1 : -1;
        bot.strafeUntil = bot.clock + TICRATE / 2 + static_cast<int>(random(bot) % TICRATE);
    }
    const bool melee = p.readyweapon == wp_fist || p.readyweapon == wp_chainsaw;
    angle_t heading = want + (bot.strafe > 0 ? ANG270 : ANG90);
    if (melee || dist > 640 * FRACUNIT)
        heading = want + (bot.strafe > 0 ? -ANG45 : ANG45);
    else if (dist < 128 * FRACUNIT)
        heading = want + ANG180 + (bot.strafe > 0 ? ANG45 : -ANG45);
    // Not off a ledge or into a wall: the other way.
    const fixed_t ax = mo->x + 64 * finecosine[heading >> ANGLETOFINESHIFT];
    const fixed_t ay = mo->y + 64 * finesine[heading >> ANGLETOFINESHIFT];
    if (!NAV_StraightWalk(mo->x, mo->y, ax, ay)) {
        bot.strafe = -bot.strafe;
        heading = want + (bot.strafe > 0 ? ANG270 : ANG90);
    }
    if (g_skill >= 1)
        moveTowards(facing, heading, cmd);
}

} // namespace

std::vector<BotWanted> g_wanted;

constexpr int kDefaultSkill = 2; // HARD

int validSkill(int skill, int otherwise)
{
    return skill >= 0 && skill <= 4 ? skill : otherwise;
}

void BOT_Init()
{
    g_any = false;
    for (Bot& bot : g_bots)
        bot = Bot();
    g_wanted.clear();
    // -botskill: the skill of the bots given none.
    const int skill = validSkill(M_ParmInt("-botskill", kDefaultSkill), kDefaultSkill);
    // -bot <slot 2-4> <name> [skill [icon]], as many as there are bots.
    for (int i = 1; i + 2 < myargc; ++i) {
        if (std::string(myargv[i]) != "-bot")
            continue;
        int slot = 0;
        if (!M_ParseInt(myargv[i + 1], slot) || slot < 2 || slot > MAXPLAYERS)
            continue;
        --slot; // (players count from 1, slots from 0)
        g_bots[slot].active = true;
        g_bots[slot].name = myargv[i + 2];
        int own = -1;
        const bool skilled = i + 3 < myargc && M_ParseInt(myargv[i + 3], own);
        g_bots[slot].skill = skilled ? validSkill(own, skill) : skill;
        if (skilled && i + 4 < myargc && myargv[i + 4][0] != '-')
            g_bots[slot].icon = myargv[i + 4];
        g_bots[slot].rng = 0x9e3779b9U * static_cast<std::uint32_t>(slot + 1);
        g_any = true;
    }
    for (const Bot& bot : g_bots)
        if (bot.active) {
            g_wanted.push_back({bot.name, bot.skill, bot.icon});
            I_Printf("BOT_Init: %s at skill %d%s%s\n", bot.name.c_str(), bot.skill,
                     bot.icon.empty() ? "" : ", icon ", bot.icon.c_str());
        }
}

const std::vector<BotWanted>& BOT_Wanted()
{
    return g_wanted;
}

void BOT_ClearPlaces()
{
    for (Bot& bot : g_bots)
        bot = Bot();
    g_any = false;
}

void BOT_Place(int slot, const BotWanted& wanted)
{
    if (slot < 0 || slot >= MAXPLAYERS)
        return;
    g_bots[slot] = Bot();
    g_bots[slot].active = true;
    g_bots[slot].name = wanted.name;
    g_bots[slot].skill = validSkill(wanted.skill, kDefaultSkill);
    g_bots[slot].icon = wanted.icon;
    g_bots[slot].rng = 0x9e3779b9U * static_cast<std::uint32_t>(slot + 1);
    g_any = true;
}

bool BOT_Any()
{
    return g_any;
}

bool BOT_IsBot(int slot)
{
    return g_any && slot >= 0 && slot < MAXPLAYERS && g_bots[slot].active;
}

const char* BOT_Name(int slot)
{
    return BOT_IsBot(slot) ? g_bots[slot].name.c_str() : nullptr;
}

const char* BOT_Icon(int slot)
{
    return BOT_IsBot(slot) && !g_bots[slot].icon.empty() ? g_bots[slot].icon.c_str() : nullptr;
}

namespace {
void buildTiccmd(int slot, int tic, ticcmd_t* cmd);
} // namespace

void BOT_BuildTiccmd(int slot, int tic, ticcmd_t* cmd)
{
    const std::uint64_t began = platform::system().microseconds();
    buildTiccmd(slot, tic, cmd);
    countCost(tic, platform::system().microseconds() - began);
}

namespace {
void buildTiccmd(int slot, int tic, ticcmd_t* cmd)
{
    *cmd = ticcmd_t();
    cmd->consistancy = G_Consistancy(slot, tic);
    Bot& bot = g_bots[slot];
    g_skill = bot.skill;
    const player_t& player = players[slot];
    if (G_Session().gamestate != GS_LEVEL || !player.mo)
        return;
    ++bot.clock;
    // Dead: USE (respawns it), after a moment, pressed then let go.
    if (player.playerstate == PST_DEAD) {
        ++bot.deadTics;
        if (bot.deadTics > TICRATE && (bot.deadTics & 8))
            cmd->buttons = BT_USE;
        bot.goal = Bot::Goal::None;
        bot.path.clear();
        bot.asked = false;
        NAV_Cancel(slot);
        return;
    }
    bot.deadTics = 0;
    if (!G_Session().deathmatch)
        return; // (co-op: later phases)
    if (tic != g_searchedTic) {
        // The tic's share of looking for paths (the first bot of the tic).
        g_searchedTic = tic;
        if (NAV_Prepare()) {
            g_cost.skip = true; // (loading the level, not playing it)
            // A new level: what each bot knew of the last one (its path, goal,
            // the items it left) let go.
            std::string who;
            for (Bot& b : g_bots)
                if (b.active) {
                    newLevel(b);
                    who += " " + b.name + " (skill " + std::to_string(b.skill) +
                           (b.icon.empty() ? "" : ", icon") + ")";
                }
            I_Printf("bots: a new level:%s\n", who.c_str());
        }
        NAV_Work(kSearchBudget);
    }
    const mobj_t* mo = player.mo;
    collect(slot, bot);

    // A player in sight, else a monster: fought, once taken in (its
    // reaction: one new or not seen for a moment; till then it goes on with
    // what it was doing).
    const mobj_t* enemy = nearestEnemy(slot, true);
    if (!enemy)
        enemy = nearestMonster(player);
    if (enemy) {
        if (enemy != bot.seen || bot.clock - bot.seenAt > TICRATE / 2)
            bot.reactUntil = bot.clock + skill().reactTics;
        bot.seen = enemy;
        bot.seenAt = bot.clock;
    }
    if (enemy && bot.clock >= bot.reactUntil) {
        fight(slot, bot, enemy, cmd);
        dodge(bot, mo, mo->angle + (static_cast<angle_t>(cmd->angleturn) << 16), cmd);
        checkStuck(bot, mo, cmd, mo->angle);
        return;
    }

    // Nothing in sight: a goal, a path to it, along it.
    const bool chaseStale = bot.goal == Bot::Goal::Enemy && bot.clock >= bot.replanAt;
    if (bot.goal != Bot::Goal::None && bot.clock > bot.goalBy) {
        // Not getting there: another goal, this item left a while.
        if (bot.goal == Bot::Goal::Item)
            forget(bot, bot.goalItem);
        bot.goal = Bot::Goal::None;
    }
    if (!bot.asked && (bot.goal == Bot::Goal::None || bot.clock >= bot.thinkAt || chaseStale)) {
        think(slot, bot);
        bot.thinkAt = bot.clock + kThinkEvery;
    }
    NavPoint point;
    if (!nextPoint(bot, mo, point)) {
        bot.goal = Bot::Goal::None;
        return;
    }
    const angle_t heading = R_PointToAngle2(mo->x, mo->y, point.x, point.y);
    const angle_t facing = turnTowards(mo, heading, cmd);
    moveTowards(facing, heading, cmd);
    dodge(bot, mo, facing, cmd);
    // A door or lift shut in the way: USE (pressed, let go, pressed).
    if ((bot.clock & 2) && NAV_UseAhead(mo->x, mo->y, mo->angle) >= 0)
        cmd->buttons |= BT_USE;
    checkStuck(bot, mo, cmd, facing);
}

} // namespace

// A game's, gone with it (core/per_game.h).
PER_GAME(g_searchedTic, g_any, g_bots, g_cost, g_skill, g_wanted);

} // namespace engine
