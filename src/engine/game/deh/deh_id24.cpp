// SPDX-License-Identifier: GPL-2.0-or-later
//
// ID24's fields (the 2024 re-release's).
//
#include "game/deh/deh_fields.h"

#include "core/per_game.h"
#include "game/deh/deh_text.h"
#include "wad/w_wad.h"

#include <array>
#include <cstring>
#include <deque>
#include <strings.h>

namespace engine::deh {

namespace {

const NamedFlag kId24Flags[] = {
    {"NORESPAWN", MF_ID24_NORESPAWN},
    {"SPECIALSTAYSSINGLE", MF_ID24_SPECIALSTAYSSINGLE},
    {"SPECIALSTAYSCOOP", MF_ID24_SPECIALSTAYSCOOP},
    {"SPECIALSTAYSDM", MF_ID24_SPECIALSTAYSDM},
};

// Translation: a 256-entry colour remap lump for its sprites.
void setTranslation(mobjinfo_t& thing, const std::string& name, Warnings& warnings)
{
    const int lump = W_CheckNumForName(name.c_str());
    if (lump < 0 || W_LumpLength(lump) < 256)
        return warnings.warn("no translation " + name);
    static std::deque<std::array<unsigned char, 256>> tables;
    PER_GAME(tables);
    tables.emplace_back();
    W_ReadLumpPart(lump, 0, 256, tables.back().data());
    thing.translation = tables.back().data();
}

// Pickup message: a [STRINGS] name. The 2024 re-release's own names
// (ID24_...) are its text files'; without them the thing's usual message
// stays (patches replace that too).
void setPickupMessage(mobjinfo_t& thing, const std::string& name, Warnings& warnings)
{
    if (const char* text = originalText(name))
        thing.pickupmessage = text;
    else if (strncasecmp(name.c_str(), "ID24_", 5) != 0)
        warnings.warn("no string named " + name);
}

// Tranmap: a translucency table lump the frame is drawn through.
void setTranmap(FrameEdit& frame, const std::string& name, Warnings& warnings)
{
    const int lump = W_CheckNumForName(name.c_str());
    if (lump < 0 || W_LumpLength(lump) < 256 * 256)
        return warnings.warn("no translucency table " + name);
    frame.state.tranmap = lump;
}

const Field<mobjinfo_t> kThings[] = {
    {"id24 bits", Takes::Flags,
     [](mobjinfo_t& thing, long bits) { thing.id24flags = static_cast<int>(bits); }, kId24Flags},
    {"translation", Takes::Text, nullptr, {}, {}, &setTranslation},
    {"pickup message", Takes::Text, nullptr, {}, {}, &setPickupMessage},
    // What it leaves when it dies.
    DEH_FIELD(mobjinfo_t, "dropped item", Thing, droppeditem),
    DEH_FIELD(mobjinfo_t, "min respawn tics", Number, minrespawntics),
    DEH_FIELD(mobjinfo_t, "respawn dice", Number, respawndice),
    DEH_FIELD(mobjinfo_t, "pickup ammo type", Number, pickupammotype),
    DEH_FIELD(mobjinfo_t, "pickup ammo category", Number, pickupammocategory),
    DEH_FIELD(mobjinfo_t, "pickup weapon type", Number, pickupweapontype),
    DEH_FIELD(mobjinfo_t, "pickup item type", Number, pickupitemtype),
    DEH_FIELD(mobjinfo_t, "pickup bonus count", Number, pickupbonuscount),
    DEH_FIELD(mobjinfo_t, "pickup sound", Number, pickupsound),
};

const Field<FrameEdit> kFrames[] = {
    {"tranmap", Takes::Text, nullptr, {}, {}, &setTranmap},
};

const Field<weaponinfo_t> kWeapons[] = {
    // The re-release's weapon wheel; there is none here.
    {"carousel icon", Takes::Text, nullptr},
};

} // namespace

const Standard kId24 = {"ID24", kThings, kFrames, kWeapons};

} // namespace engine::deh
