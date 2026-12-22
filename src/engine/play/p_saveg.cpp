// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// DESCRIPTION:
//	Archiving: SaveGame I/O.
//
//	Rewritten as explicit, layout-independent serialization (see
//	p_saveg.h). Differences from vanilla, all of which only affect a game
//	after it has been loaded:
//	  * platforms in stasis (stopped perpetual lifts) are saved; vanilla
//	    dropped them, so they vanished on load;
//	  * flickering lights (T_FireFlicker) are saved; vanilla dropped them;
//	  * mobj tracers are cleared like targets instead of being left as
//	    dangling pointers.
//

#include "play/p_saveg.h"

#include "core/doomstat.h"
#include "core/z_zone.h"
#include "play/p_local.h"
#include "play/p_scroll.h"
#include "render/r_state.h"
#include "sys/i_system.h"
#include "game/g_session.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>
#include <utility>

#include <zlib.h>

namespace engine {


//
// SaveArchive
//

// zlib's window and memory, small (~40 KiB to pack, ~35 KiB to unpack):
// a save is mostly zeros.
constexpr int kPackWindowBits = 12;
constexpr int kPackMemLevel = 5;
constexpr std::size_t kStaged = 4096;

struct SaveArchive::Zip
{
    explicit Zip(bool packing) : packing(packing)
    {
        const int ok = packing ? deflateInit2(&z, 1, Z_DEFLATED, kPackWindowBits, kPackMemLevel,
                                              Z_DEFAULT_STRATEGY)
                               : inflateInit(&z);
        if (ok != Z_OK)
            I_Error("SaveArchive: zlib could not start");
    }
    ~Zip()
    {
        if (packing)
            deflateEnd(&z);
        else
            inflateEnd(&z);
    }
    Zip(const Zip&) = delete;
    Zip& operator=(const Zip&) = delete;

    z_stream z{};
    bool packing;
    std::array<byte, kStaged> staged{};
    std::size_t count = 0; // saving: bytes staged; loading: bytes unpacked here
    std::size_t at = 0;    // loading: the next one
    bool ended = false;    // loading: the stream's end reached
};

SaveArchive::SaveArchive() = default;
SaveArchive::SaveArchive(SaveArchive&&) noexcept = default;
SaveArchive& SaveArchive::operator=(SaveArchive&&) noexcept = default;
SaveArchive::~SaveArchive() = default;

namespace {
// Packs what is staged into the buffer (Z_FINISH: and ends the stream).
void deflateStaged(z_stream& z, byte* staged, std::size_t& count, std::vector<byte>& out, int flush)
{
    z.next_in = staged;
    z.avail_in = static_cast<uInt>(count);
    int result = Z_OK;
    do {
        const std::size_t before = out.size();
        out.resize(before + kStaged);
        z.next_out = out.data() + before;
        z.avail_out = static_cast<uInt>(kStaged);
        result = deflate(&z, flush);
        out.resize(out.size() - z.avail_out);
        if (result == Z_STREAM_ERROR)
            I_Error("SaveArchive: packing failed");
    } while (z.avail_in > 0 || (flush == Z_FINISH && result != Z_STREAM_END));
    count = 0;
}
} // namespace

void SaveArchive::pack()
{
    zip_ = std::make_unique<Zip>(true);
}

std::vector<byte> SaveArchive::finish()
{
    if (zip_ && zip_->packing) {
        deflateStaged(zip_->z, zip_->staged.data(), zip_->count, buffer_, Z_FINISH);
        zip_.reset();
    }
    return std::move(buffer_);
}

void SaveArchive::put(const byte* data, std::size_t size)
{
    if (!zip_) {
        buffer_.insert(buffer_.end(), data, data + size);
        return;
    }
    while (size > 0) {
        const std::size_t n = std::min(size, kStaged - zip_->count);
        std::memcpy(zip_->staged.data() + zip_->count, data, n);
        zip_->count += n;
        data += n;
        size -= n;
        if (zip_->count == kStaged)
            deflateStaged(zip_->z, zip_->staged.data(), zip_->count, buffer_, Z_NO_FLUSH);
    }
}

void SaveArchive::get(byte* data, std::size_t size)
{
    if (!zip_) {
        if (pos_ + size > size_)
            I_Error("Savegame is truncated");
        std::memcpy(data, reader_ + pos_, size);
        pos_ += size;
        return;
    }
    Zip& zip = *zip_;
    while (size > 0) {
        if (zip.at == zip.count) {
            if (zip.ended)
                I_Error("Savegame is truncated");
            zip.z.next_out = zip.staged.data();
            zip.z.avail_out = static_cast<uInt>(kStaged);
            const int result = inflate(&zip.z, Z_NO_FLUSH);
            if (result != Z_OK && result != Z_STREAM_END)
                I_Error("Savegame is damaged");
            zip.ended = result == Z_STREAM_END;
            zip.count = kStaged - zip.z.avail_out;
            zip.at = 0;
            if (zip.count == 0 && !zip.ended)
                I_Error("Savegame is truncated");
        }
        const std::size_t n = std::min(size, zip.count - zip.at);
        std::memcpy(data, zip.staged.data() + zip.at, n);
        zip.at += n;
        data += n;
        size -= n;
    }
}

bool SaveArchive::unpackStart(const byte* data, std::size_t size, byte* out, std::size_t count)
{
    z_stream z{};
    if (inflateInit(&z) != Z_OK)
        return false;
    z.next_in = const_cast<byte*>(data);
    z.avail_in = static_cast<uInt>(size);
    z.next_out = out;
    z.avail_out = static_cast<uInt>(count);
    int result = Z_OK;
    while (z.avail_out > 0 && result == Z_OK)
        result = inflate(&z, Z_NO_FLUSH);
    const bool whole = z.avail_out == 0 && (result == Z_OK || result == Z_STREAM_END);
    inflateEnd(&z);
    return whole;
}

SaveArchive SaveArchive::forSaving()
{
    SaveArchive ar;
    ar.buffer_.reserve(64 * 1024);
    return ar;
}

SaveArchive SaveArchive::forLoading(const byte* data, std::size_t size, int version)
{
    SaveArchive ar;
    ar.reader_ = data;
    ar.size_ = size;
    ar.version_ = version;
    if (version >= 9) {
        ar.zip_ = std::make_unique<Zip>(false);
        ar.zip_->z.next_in = const_cast<byte*>(data);
        ar.zip_->z.avail_in = static_cast<uInt>(size);
    }
    return ar;
}

std::uint32_t SaveArchive::read32()
{
    byte p[4];
    get(p, sizeof p);
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

void SaveArchive::write32(std::uint32_t v)
{
    const byte p[4] = {static_cast<byte>(v), static_cast<byte>(v >> 8), static_cast<byte>(v >> 16),
                       static_cast<byte>(v >> 24)};
    put(p, sizeof p);
}

void SaveArchive::bytes(void* data, std::size_t size)
{
    if (loading())
        get(static_cast<byte*>(data), size);
    else
        put(static_cast<const byte*>(data), size);
}

bool SaveArchive::checkedIndex(std::int32_t i, int count) const
{
    if (i == -1)
        return false;
    if (i < 0 || i >= count)
        I_Error("Savegame has an invalid reference (%d of %d)", static_cast<int>(i), count);
    return true;
}

namespace {

// Thinker kinds in the stream. Values are part of the file format.
enum class SavedThinker : std::int32_t
{
    End = 0,
    Mobj = 1,
    Ceiling = 2,
    Door = 3,
    Floor = 4,
    Plat = 5,
    LightFlash = 6,
    Strobe = 7,
    Glow = 8,
    FireFlicker = 9,
    Elevator = 10, // version 3
    Scroll = 11,
    Pusher = 12,
};

//
// Per-structure descriptions, shared by saving and loading.
//

void serialize(SaveArchive& ar, ticcmd_t& c)
{
    ar(c.forwardmove);
    ar(c.sidemove);
    ar(c.angleturn);
    ar(c.consistancy);
    ar(c.chatchar);
    ar(c.buttons);
}

void serialize(SaveArchive& ar, mapthing_t& t)
{
    ar(t.x);
    ar(t.y);
    ar(t.angle);
    ar(t.type);
    ar(t.options);
}

void serialize(SaveArchive& ar, player_t& p)
{
    ar(p.playerstate);
    serialize(ar, p.cmd);
    ar(p.viewz);
    ar(p.viewheight);
    ar(p.deltaviewheight);
    ar(p.bob);
    ar(p.health);
    ar(p.armorpoints);
    ar(p.armortype);
    ar(p.powers);
    ar(p.cards);
    ar(p.backpack);
    ar(p.frags);
    ar(p.readyweapon);
    ar(p.pendingweapon);
    ar(p.weaponowned);
    ar(p.ammo);
    ar(p.maxammo);
    ar(p.attackdown);
    ar(p.usedown);
    ar(p.cheats);
    ar(p.refire);
    ar(p.killcount);
    ar(p.itemcount);
    ar(p.secretcount);
    ar(p.damagecount);
    ar(p.bonuscount);
    ar(p.extralight);
    ar(p.fixedcolormap);
    ar(p.colormap);
    for (pspdef_t& psp : p.psprites) {
        ar.index(psp.state, states, numstates);
        ar(psp.tics);
        ar(psp.sx);
        ar(psp.sy);
    }
    ar(p.didsecret);
}

void serialize(SaveArchive& ar, mobj_t& mo)
{
    ar(mo.x);
    ar(mo.y);
    ar(mo.z);
    ar(mo.angle);
    ar(mo.sprite);
    ar(mo.frame);
    ar(mo.floorz);
    ar(mo.ceilingz);
    ar(mo.radius);
    ar(mo.height);
    ar(mo.momx);
    ar(mo.momy);
    ar(mo.momz);
    ar(mo.validcount);
    ar(mo.type);
    ar(mo.tics);
    ar.index(mo.state, states, numstates);
    ar(mo.flags);
    if (ar.has(4)) {
        ar(mo.flags2);
        ar(mo.intflags);
        ar(mo.pursuecount);
        ar(mo.strafecount);
        ar(mo.gear);
    } else if (ar.loading()) {
        mo.flags2 = mobjinfo[mo.type].flags2;
    }
    ar(mo.health);
    ar(mo.movedir);
    ar(mo.movecount);
    ar(mo.reactiontime);
    ar(mo.threshold);
    ar.index(mo.player, players, MAXPLAYERS);
    ar(mo.lastlook);
    serialize(ar, mo.spawnpoint);
}

void serialize(SaveArchive& ar, ceiling_t& c)
{
    ar(c.type);
    ar.index(c.sector, P_Level().sectors);
    ar(c.bottomheight);
    ar(c.topheight);
    ar(c.speed);
    ar(c.crush);
    ar(c.direction);
    ar(c.tag);
    ar(c.olddirection);
    if (ar.has(3)) {
        ar(c.newspecial);
        ar(c.texture);
        ar(c.oldspeed);
    } else {
        c.newspecial = 0;
        c.texture = 0;
        c.oldspeed = 0;
    }
}

void serialize(SaveArchive& ar, vldoor_t& d)
{
    ar(d.type);
    ar.index(d.sector, P_Level().sectors);
    ar(d.topheight);
    ar(d.speed);
    ar(d.direction);
    ar(d.topwait);
    ar(d.topcountdown);
    if (ar.has(3)) {
        ar.index(d.line, P_Level().lines);
        ar(d.lighttag);
    } else {
        d.line = nullptr;
        d.lighttag = 0;
    }
}

void serialize(SaveArchive& ar, scroll_t& s)
{
    ar(s.dx);
    ar(s.dy);
    ar(s.affectee);
    ar(s.control);
    ar(s.last_height);
    ar(s.vdx);
    ar(s.vdy);
    ar(s.accel);
    ar(s.type);
}

void serialize(SaveArchive& ar, pusher_t& p)
{
    ar(p.type);
    ar(p.x_mag);
    ar(p.y_mag);
    ar(p.magnitude);
    ar(p.radius);
    ar(p.x);
    ar(p.y);
    ar(p.affectee);
    if (ar.loading()) // the sector's push thing, loaded before
        p.source = p.type == p_push ? P_GetPushThing(p.affectee) : nullptr;
}

void serialize(SaveArchive& ar, elevator_t& e)
{
    ar(e.type);
    ar.index(e.sector, P_Level().sectors);
    ar(e.direction);
    ar(e.floordestheight);
    ar(e.ceilingdestheight);
    ar(e.speed);
}

void serialize(SaveArchive& ar, floormove_t& f)
{
    ar(f.type);
    ar(f.crush);
    ar.index(f.sector, P_Level().sectors);
    ar(f.direction);
    ar(f.newspecial);
    ar(f.texture);
    ar(f.floordestheight);
    ar(f.speed);
}

void serialize(SaveArchive& ar, plat_t& p)
{
    ar.index(p.sector, P_Level().sectors);
    ar(p.speed);
    ar(p.low);
    ar(p.high);
    ar(p.wait);
    ar(p.count);
    ar(p.status);
    ar(p.oldstatus);
    ar(p.crush);
    ar(p.tag);
    ar(p.type);
}

void serialize(SaveArchive& ar, lightflash_t& l)
{
    ar.index(l.sector, P_Level().sectors);
    ar(l.count);
    ar(l.maxlight);
    ar(l.minlight);
    ar(l.maxtime);
    ar(l.mintime);
}

void serialize(SaveArchive& ar, strobe_t& s)
{
    ar.index(s.sector, P_Level().sectors);
    ar(s.count);
    ar(s.minlight);
    ar(s.maxlight);
    ar(s.darktime);
    ar(s.brighttime);
}

void serialize(SaveArchive& ar, glow_t& g)
{
    ar.index(g.sector, P_Level().sectors);
    ar(g.minlight);
    ar(g.maxlight);
    ar(g.direction);
}

void serialize(SaveArchive& ar, fireflicker_t& f)
{
    ar.index(f.sector, P_Level().sectors);
    ar(f.count);
    ar(f.maxlight);
    ar(f.minlight);
}

template <typename T>
bool inList(thinker_t* th, const std::vector<T*>& list)
{
    for (T* t : list) {
        if (t && &t->thinker == th)
            return true;
    }
    return false;
}

// Which of its sector's movers a special is (its floor's, its ceiling's,
// both, or neither).
enum class Owns
{
    Nothing,
    Floor,
    Ceiling,
    Both,
};

// Writes one sector special: kind, "active" flag (stasis specials have no
// thinker function), then the fields.
template <typename T>
void saveSpecial(SaveArchive& ar, SavedThinker kind, thinker_t* th)
{
    auto k = static_cast<std::int32_t>(kind);
    std::int32_t active = !th->isStopped();
    ar(k);
    ar(active);
    serialize(ar, *reinterpret_cast<T*>(th));
}

// Whether a special has a sector it may move (scrollers and pushers act
// on sector numbers).
template <typename T, typename = void>
constexpr bool hasSector = false;
template <typename T>
constexpr bool hasSector<T, std::void_t<decltype(std::declval<T>().sector)>> = true;

// Allocates, reads and links one sector special.
template <typename T>
T* loadSpecial(SaveArchive& ar, Owns owns)
{
    std::int32_t active = 0;
    ar(active);
    T* special = Z_New<T>(PU_LEVEL);
    std::memset(static_cast<void*>(special), 0, sizeof(T));
    serialize(ar, *special);
    if (active)
        special->thinker.template start<T>();
    if constexpr (hasSector<T>) {
        if (owns == Owns::Floor || owns == Owns::Both)
            P_FloorData(special->sector) = special;
        if (owns == Owns::Ceiling || owns == Owns::Both)
            P_CeilingData(special->sector) = special;
    }
    P_AddThinker(&special->thinker);
    return special;
}

} // namespace

//
// Players
//
void P_SerializePlayers(SaveArchive& ar)
{
    for (int i = 0; i < MAXPLAYERS; ++i) {
        if (!G_Session().playeringame[i])
            continue;
        player_t& p = players[i];
        serialize(ar, p);
        if (ar.loading()) {
            // Restored when the player's map object is loaded.
            p.mo = nullptr;
            p.message = nullptr;
            p.attacker = nullptr;
        }
    }
}

//
// World: sector, line and side state that can change during play.
//
void P_SerializeWorld(SaveArchive& ar)
{
    for (int i = 0; i < P_Level().sectors.size(); ++i) {
        sector_t& sec = P_Level().sectors[i];
        // Version 3 keeps heights exactly (slow movers leave fractions);
        // earlier ones in whole units, as the original games' saves.
        const int shift = ar.has(3) ? 0 : FRACBITS;
        std::int32_t floorh = sec.floorheight >> shift;
        std::int32_t ceilh = sec.ceilingheight >> shift;
        ar(floorh);
        ar(ceilh);
        ar(sec.floorpic);
        ar(sec.ceilingpic);
        ar(sec.lightlevel);
        ar(sec.special);
        ar(sec.tag);
        if (ar.has(3)) {
            ar(sec.stairlock);
            ar(sec.prevsec);
            ar(sec.nextsec);
            ar(sec.floor_xoffs);
            ar(sec.floor_yoffs);
            ar(sec.ceiling_xoffs);
            ar(sec.ceiling_yoffs);
        }
        // Version 5: ID24's tint, which lines change during play (older
        // saves keep the one the level starts with).
        if (ar.has(5))
            ar(sec.tint);
        if (ar.loading()) {
            sec.floorheight = static_cast<fixed_t>(static_cast<std::uint32_t>(floorh) << shift);
            sec.ceilingheight = static_cast<fixed_t>(static_cast<std::uint32_t>(ceilh) << shift);
            P_SectorsMoved();
            sec.specialdata = nullptr;
            sec.ceilingdata = nullptr;
            sec.soundtarget = nullptr;
        }
    }

    for (int i = 0; i < P_Level().lines.size(); ++i) {
        line_t& li = P_Level().lines[i];
        ar(li.flags);
        ar(li.special);
        ar(li.tag);
        for (int sidenum : li.sidenum) {
            if (sidenum == -1)
                continue;
            side_t& si = P_Level().sides[sidenum];
            const int shift = ar.has(3) ? 0 : FRACBITS; // (as heights)
            std::int32_t texoff = si.textureoffset >> shift;
            std::int32_t rowoff = si.rowoffset >> shift;
            ar(texoff);
            ar(rowoff);
            ar(si.toptexture);
            ar(si.bottomtexture);
            ar(si.midtexture);
            if (ar.loading()) {
                si.textureoffset =
                    static_cast<fixed_t>(static_cast<std::uint32_t>(texoff) << shift);
                si.rowoffset = static_cast<fixed_t>(static_cast<std::uint32_t>(rowoff) << shift);
            }
        }
    }
}

//
// Map objects
//
void P_SerializeThinkers(SaveArchive& ar)
{
    if (!ar.loading()) {
        for (mobj_t* mo : P_Mobjs()) {
            auto kind = static_cast<std::int32_t>(SavedThinker::Mobj);
            ar(kind);
            serialize(ar, *mo);
        }
        auto end = static_cast<std::int32_t>(SavedThinker::End);
        ar(end);
        return;
    }

    // Remove everything the freshly loaded level spawned.
    thinker_t& cap = thinker_internal::g_thinkercap;
    for (thinker_t* th = cap.next; th != &cap;) {
        thinker_t* next = th->next;
        if (th->thinksAs<mobj_t>())
            P_RemoveMobj(reinterpret_cast<mobj_t*>(th));
        else
            Z_Free(th);
        th = next;
    }
    P_InitThinkers();

    for (;;) {
        std::int32_t kind = 0;
        ar(kind);
        if (kind == static_cast<std::int32_t>(SavedThinker::End))
            return;
        if (kind != static_cast<std::int32_t>(SavedThinker::Mobj))
            I_Error("Unknown thinker %d in savegame", static_cast<int>(kind));

        auto* mobj = Z_New<mobj_t>(PU_LEVEL);
        std::memset(static_cast<void*>(mobj), 0, sizeof(*mobj));
        serialize(ar, *mobj);
        if (mobj->player)
            mobj->player->mo = mobj;
        P_SetThingPosition(mobj);
        mobj->info = &mobjinfo[mobj->type];
        mobj->floorz = mobj->subsector->sector->floorheight;
        mobj->dropoffz = mobj->floorz; // (until it moves)
        mobj->ceilingz = mobj->subsector->sector->ceilingheight;
        mobj->thinker.start<mobj_t>();
        P_AddThinker(&mobj->thinker);
    }
}

//
// Sector specials
//
void P_SerializeSpecials(SaveArchive& ar)
{
    if (!ar.loading()) {
        for (thinker_t* th : P_Thinkers()) {
            if (th->isStopped()) {
                // In stasis: only reachable through the active lists.
                if (inList(th, activeceilings))
                    saveSpecial<ceiling_t>(ar, SavedThinker::Ceiling, th);
                else if (inList(th, activeplats))
                    saveSpecial<plat_t>(ar, SavedThinker::Plat, th);
                continue;
            }
            if (th->thinksAs<ceiling_t>())
                saveSpecial<ceiling_t>(ar, SavedThinker::Ceiling, th);
            else if (th->thinksAs<vldoor_t>())
                saveSpecial<vldoor_t>(ar, SavedThinker::Door, th);
            else if (th->thinksAs<floormove_t>())
                saveSpecial<floormove_t>(ar, SavedThinker::Floor, th);
            else if (th->thinksAs<plat_t>())
                saveSpecial<plat_t>(ar, SavedThinker::Plat, th);
            else if (th->thinksAs<lightflash_t>())
                saveSpecial<lightflash_t>(ar, SavedThinker::LightFlash, th);
            else if (th->thinksAs<strobe_t>())
                saveSpecial<strobe_t>(ar, SavedThinker::Strobe, th);
            else if (th->thinksAs<glow_t>())
                saveSpecial<glow_t>(ar, SavedThinker::Glow, th);
            else if (th->thinksAs<fireflicker_t>())
                saveSpecial<fireflicker_t>(ar, SavedThinker::FireFlicker, th);
            else if (th->thinksAs<elevator_t>())
                saveSpecial<elevator_t>(ar, SavedThinker::Elevator, th);
            else if (th->thinksAs<scroll_t>())
                saveSpecial<scroll_t>(ar, SavedThinker::Scroll, th);
            else if (th->thinksAs<pusher_t>())
                saveSpecial<pusher_t>(ar, SavedThinker::Pusher, th);
        }
        auto end = static_cast<std::int32_t>(SavedThinker::End);
        ar(end);
        return;
    }

    for (;;) {
        std::int32_t kind = 0;
        ar(kind);
        switch (static_cast<SavedThinker>(kind)) {
        case SavedThinker::End:
            return;
        case SavedThinker::Ceiling:
            P_AddActiveCeiling(loadSpecial<ceiling_t>(ar, Owns::Ceiling));
            break;
        case SavedThinker::Door:
            loadSpecial<vldoor_t>(ar, Owns::Ceiling);
            break;
        case SavedThinker::Floor:
            loadSpecial<floormove_t>(ar, Owns::Floor);
            break;
        case SavedThinker::Plat:
            P_AddActivePlat(loadSpecial<plat_t>(ar, Owns::Floor));
            break;
        case SavedThinker::LightFlash:
            loadSpecial<lightflash_t>(ar, Owns::Nothing);
            break;
        case SavedThinker::Strobe:
            loadSpecial<strobe_t>(ar, Owns::Nothing);
            break;
        case SavedThinker::Glow:
            loadSpecial<glow_t>(ar, Owns::Nothing);
            break;
        case SavedThinker::FireFlicker:
            loadSpecial<fireflicker_t>(ar, Owns::Nothing);
            break;
        case SavedThinker::Elevator:
            loadSpecial<elevator_t>(ar, Owns::Both);
            break;
        case SavedThinker::Scroll:
            loadSpecial<scroll_t>(ar, Owns::Nothing);
            break;
        case SavedThinker::Pusher: {
            auto* p = loadSpecial<pusher_t>(ar, Owns::Nothing);
            if (p->type == p_push && !p->source)
                P_RemoveThinker(&p->thinker); // its thing is gone
            break;
        }
        default:
            I_Error("Unknown special %d in savegame", static_cast<int>(kind));
        }
    }
}

} // namespace engine
