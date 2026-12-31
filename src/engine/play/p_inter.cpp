// SPDX-License-Identifier: GPL-2.0-or-later
//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or (at
// your option) any later version. (id Software's 1999 GPL release names
// no version; see LICENSE and github.com/id-Software/DOOM.)
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
// $Log:$
//
// DESCRIPTION:
//	Handling interactions (i.e., collisions).
//
//-----------------------------------------------------------------------------


// Data.
#include "core/deh_tables.h"
#include "core/per_game.h"
#include "core/doomdef.h"
#include "core/dstrings.h"
#include "core/sounds.h"

#include "core/doomstat.h"

#include "core/m_random.h"
#include "sys/i_system.h"

#include "ui/am_map.h"

#include "play/p_local.h"
#include "play/p_mbf.h"

#include "sound/s_sound.h"

#include "play/p_inter.h"
#include "core/deh_misc.h"
#include "game/g_session.h"
#include "play/p_rules.h"

namespace engine {


constexpr auto BONUSADD = 6;


// a weapon is found with two clip loads,
// a big item has five clip loads
static int g_maxammo[NUMAMMO] = {200, 50, 300, 50};
static int clipammo[NUMAMMO] = {10, 4, 20, 1};
const int* const maxammo = g_maxammo;

int* DEH_EditMaxAmmo()
{
    return g_maxammo;
}

int* DEH_EditClipAmmo()
{
    return clipammo;
}


//
// GET STUFF
//

//
// P_GiveAmmo
// Num is the number of clip loads,
// not the individual count (0= 1/2 clip).
// Returns false if the ammo can't be picked up at all
//

static boolean P_GiveAmmo(player_t* player, ammotype_t ammo, int num)
{
    int oldammo;

    if (ammo == am_noammo)
        return false;

    if (static_cast<unsigned>(ammo) > NUMAMMO) // (negative too)
        I_Error("P_GiveAmmo: bad type %i", ammo);

    if (player->ammo[ammo] == player->maxammo[ammo])
        return false;

    if (num)
        num *= clipammo[ammo];
    else
        num = clipammo[ammo] / 2;

    if (G_Session().gameskill == sk_baby || G_Session().gameskill == sk_nightmare) {
        // give double ammo in trainer mode,
        // you'll need in nightmare
        num <<= 1;
    }


    oldammo = player->ammo[ammo];
    player->ammo[ammo] += num;

    if (player->ammo[ammo] > player->maxammo[ammo])
        player->ammo[ammo] = player->maxammo[ammo];

    if (P_Rules().mbf21) {
        // MBF21: from a weapon that allows it, to the highest one the ammo
        // now makes usable (that it did not before).
        if ((weaponinfo[player->readyweapon].flags & WPF_AUTOSWITCHFROM) &&
            weaponinfo[player->readyweapon].ammo != ammo) {
            for (int i = NUMWEAPONS - 1; i > player->readyweapon; --i) {
                const weaponinfo_t& w = weaponinfo[i];
                if (player->weaponowned[i] && !(w.flags & WPF_NOAUTOSWITCHTO) && w.ammo == ammo &&
                    w.ammopershot > oldammo && w.ammopershot <= player->ammo[ammo]) {
                    player->pendingweapon = static_cast<weapontype_t>(i);
                    break;
                }
            }
        }
        return true;
    }

    // If non zero ammo,
    // don't change up weapons,
    // player was lower on purpose.
    if (oldammo)
        return true;

    // We were down to zero,
    // so select a new weapon.
    // Preferences are not user selectable.
    switch (ammo) {
    case am_clip:
        if (player->readyweapon == wp_fist) {
            if (player->weaponowned[wp_chaingun])
                player->pendingweapon = wp_chaingun;
            else
                player->pendingweapon = wp_pistol;
        }
        break;

    case am_shell:
        if (player->readyweapon == wp_fist || player->readyweapon == wp_pistol) {
            if (player->weaponowned[wp_shotgun])
                player->pendingweapon = wp_shotgun;
        }
        break;

    case am_cell:
        if (player->readyweapon == wp_fist || player->readyweapon == wp_pistol) {
            if (player->weaponowned[wp_plasma])
                player->pendingweapon = wp_plasma;
        }
        break;

    case am_misl:
        if (player->readyweapon == wp_fist) {
            if (player->weaponowned[wp_missile])
                player->pendingweapon = wp_missile;
        }
    default:
        break;
    }

    return true;
}


//
// P_GiveWeapon
// The weapon name may have a MF_DROPPED flag ored in.
//
static boolean P_GiveWeapon(player_t* player, weapontype_t weapon, boolean dropped)
{
    boolean gaveammo;
    boolean gaveweapon;

    if (G_Session().netgame && (G_Session().deathmatch != 2) && !dropped) {
        // leave placed weapons forever on net games
        if (player->weaponowned[weapon])
            return false;

        player->bonuscount += BONUSADD;
        player->weaponowned[weapon] = true;

        if (G_Session().deathmatch)
            P_GiveAmmo(player, weaponinfo[weapon].ammo, 5);
        else
            P_GiveAmmo(player, weaponinfo[weapon].ammo, 2);
        player->pendingweapon = weapon;

        if (player == &players[G_Session().consoleplayer])
            S_StartSound(nullptr, sfx_wpnup);
        return false;
    }

    if (weaponinfo[weapon].ammo != am_noammo) {
        // give one clip with a dropped weapon,
        // two clips with a found weapon
        if (dropped)
            gaveammo = P_GiveAmmo(player, weaponinfo[weapon].ammo, 1);
        else
            gaveammo = P_GiveAmmo(player, weaponinfo[weapon].ammo, 2);
    } else
        gaveammo = false;

    if (player->weaponowned[weapon])
        gaveweapon = false;
    else {
        gaveweapon = true;
        player->weaponowned[weapon] = true;
        player->pendingweapon = weapon;
    }

    return (gaveweapon || gaveammo);
}


//
// P_GiveBody
// Returns false if the body isn't needed at all
//
static boolean P_GiveBody(player_t* player, int num)
{
    if (player->health >= MAXHEALTH)
        return false;

    player->health += num;
    if (player->health > MAXHEALTH)
        player->health = MAXHEALTH;
    player->mo->health = player->health;

    return true;
}


//
// P_GiveArmor
// Returns false if the armor is worse
// than the current armor.
//
static boolean P_GiveArmor(player_t* player, int armortype)
{
    int hits;

    hits = armortype * 100;
    if (player->armorpoints >= hits)
        return false; // don't pick up

    player->armortype = armortype;
    player->armorpoints = hits;

    return true;
}


//
// P_GiveCard
//
static void P_GiveCard(player_t* player, card_t card)
{
    if (player->cards[card])
        return;

    player->bonuscount = BONUSADD;
    player->cards[card] = true;
}


//
// P_GivePower
//
boolean P_GivePower(player_t* player, int /*powertype_t*/ power)
{
    if (power == pw_invulnerability) {
        player->powers[power] = INVULNTICS;
        return true;
    }

    if (power == pw_invisibility) {
        player->powers[power] = INVISTICS;
        player->mo->flags |= MF_SHADOW;
        return true;
    }

    if (power == pw_infrared) {
        player->powers[power] = INFRATICS;
        return true;
    }

    if (power == pw_ironfeet) {
        player->powers[power] = IRONTICS;
        return true;
    }

    if (power == pw_strength) {
        P_GiveBody(player, 100);
        player->powers[power] = 1;
        return true;
    }

    if (player->powers[power])
        return false; // already got it

    player->powers[power] = 1;
    return true;
}


//
// P_TouchSpecialThing
//
// ID24's generic pickups: the original item whose pickup the thing's
// fields ask for, as its sprite (so it gives, says and sounds the same);
// kPickupMessage for one that only shows its message, kPickupOwn for ammo
// of a weapon's or backpack's measure, -1 when it has no such fields.
constexpr int kPickupMessage = -2;
constexpr int kPickupOwn = -3;

static int P_GenericPickup(const mobjinfo_t* info)
{
    static const spritenum_t kItems[] = {
        SPR_BKEY, SPR_YKEY, SPR_RKEY, SPR_BSKU, SPR_YSKU, SPR_RSKU, SPR_BPAK,
        SPR_BON1, SPR_STIM, SPR_MEDI, SPR_SOUL, SPR_MEGA, SPR_BON2, SPR_ARM1,
        SPR_ARM2, SPR_PMAP, SPR_PVIS, SPR_PSTR, SPR_PINS, SPR_SUIT, SPR_PINV,
    };
    if (info->pickupitemtype == PICKUP_MESSAGE)
        return kPickupMessage;
    if (info->pickupitemtype > PICKUP_MESSAGE && info->pickupitemtype <= PICKUP_INVULNSPHERE)
        return kItems[info->pickupitemtype - 1];
    switch (info->pickupweapontype) {
    case wp_shotgun:
        return SPR_SHOT;
    case wp_supershotgun:
        return SPR_SGN2;
    case wp_chaingun:
        return SPR_MGUN;
    case wp_missile:
        return SPR_LAUN;
    case wp_plasma:
        return SPR_PLAS;
    case wp_bfg:
        return SPR_BFUG;
    case wp_chainsaw:
        return SPR_CSAW;
    default:
        break;
    }
    if (info->pickupammotype >= 0 && info->pickupammotype < NUMAMMO) {
        static const spritenum_t kClip[NUMAMMO] = {SPR_CLIP, SPR_SHEL, SPR_CELL, SPR_ROCK};
        static const spritenum_t kBox[NUMAMMO] = {SPR_AMMO, SPR_SBOX, SPR_CELP, SPR_BROK};
        if (info->pickupammocategory == PICKUP_CLIPAMMO)
            return kClip[info->pickupammotype];
        if (info->pickupammocategory == PICKUP_BOXAMMO)
            return kBox[info->pickupammotype];
        if (info->pickupammocategory == PICKUP_WEAPONAMMO ||
            info->pickupammocategory == PICKUP_BACKPACKAMMO)
            return kPickupOwn;
    }
    return -1;
}

void P_TouchSpecialThing(mobj_t* special, mobj_t* toucher)
{
    player_t* player;
    int i;
    fixed_t delta;
    int sound;

    delta = special->z - toucher->z;

    if (delta > toucher->height || delta < -8 * FRACUNIT) {
        // out of reach
        return;
    }


    sound = sfx_itemup;
    player = toucher->player;

    // Dead thing touching.
    // Can happen with a sliding player corpse.
    if (toucher->health <= 0)
        return;

    // Identify by sprite (or the pickup an ID24 thing asks for).
    const int generic = P_GenericPickup(special->info);
    int sprite = generic >= 0 ? generic : special->sprite;
    if (generic == kPickupMessage) {
        sprite = -1;
    } else if (generic == kPickupOwn) {
        // Ammo as a weapon (two clips' worth, one dropped) or a backpack
        // (one) gives it.
        const auto ammo = static_cast<ammotype_t>(special->info->pickupammotype);
        const int clips = special->info->pickupammocategory == PICKUP_BACKPACKAMMO ? 1
                          : (special->flags & MF_DROPPED)                          ? 1
                                                                                   : 2;
        if (!P_GiveAmmo(player, ammo, clips))
            return;
        sprite = -1;
    }
    switch (sprite) {
    case -1: // (an ID24 pickup done above)
        break;
        // armor
    case SPR_ARM1:
        if (!P_GiveArmor(player, DEH_Misc().greenArmorClass))
            return;
        player->message = GOTARMOR;
        break;

    case SPR_ARM2:
        if (!P_GiveArmor(player, DEH_Misc().blueArmorClass))
            return;
        player->message = GOTMEGA;
        break;

        // bonus items
    case SPR_BON1:
        player->health++; // can go over 100%
        if (player->health > DEH_Misc().maxHealth)
            player->health = DEH_Misc().maxHealth;
        player->mo->health = player->health;
        player->message = GOTHTHBONUS;
        break;

    case SPR_BON2:
        player->armorpoints++; // can go over 100%
        if (player->armorpoints > DEH_Misc().maxArmor)
            player->armorpoints = DEH_Misc().maxArmor;
        if (!player->armortype)
            player->armortype = DEH_Misc().greenArmorClass;
        player->message = GOTARMBONUS;
        break;

    case SPR_SOUL:
        player->health += DEH_Misc().soulsphereHealth;
        if (player->health > DEH_Misc().maxSoulsphere)
            player->health = DEH_Misc().maxSoulsphere;
        player->mo->health = player->health;
        player->message = GOTSUPER;
        sound = sfx_getpow;
        break;

    case SPR_MEGA:
        if (D_Game().gamemode != commercial)
            return;
        player->health = DEH_Misc().megasphereHealth;
        player->mo->health = player->health;
        P_GiveArmor(player, DEH_Misc().blueArmorClass);
        player->message = GOTMSPHERE;
        sound = sfx_getpow;
        break;

        // cards
        // leave cards for everyone
    case SPR_BKEY:
        if (!player->cards[it_bluecard])
            player->message = GOTBLUECARD;
        P_GiveCard(player, it_bluecard);
        if (!G_Session().netgame)
            break;
        return;

    case SPR_YKEY:
        if (!player->cards[it_yellowcard])
            player->message = GOTYELWCARD;
        P_GiveCard(player, it_yellowcard);
        if (!G_Session().netgame)
            break;
        return;

    case SPR_RKEY:
        if (!player->cards[it_redcard])
            player->message = GOTREDCARD;
        P_GiveCard(player, it_redcard);
        if (!G_Session().netgame)
            break;
        return;

    case SPR_BSKU:
        if (!player->cards[it_blueskull])
            player->message = GOTBLUESKUL;
        P_GiveCard(player, it_blueskull);
        if (!G_Session().netgame)
            break;
        return;

    case SPR_YSKU:
        if (!player->cards[it_yellowskull])
            player->message = GOTYELWSKUL;
        P_GiveCard(player, it_yellowskull);
        if (!G_Session().netgame)
            break;
        return;

    case SPR_RSKU:
        if (!player->cards[it_redskull])
            player->message = GOTREDSKULL;
        P_GiveCard(player, it_redskull);
        if (!G_Session().netgame)
            break;
        return;

        // medikits, heals
    case SPR_STIM:
        if (!P_GiveBody(player, 10))
            return;
        player->message = GOTSTIM;
        break;

    case SPR_MEDI:
        if (!P_GiveBody(player, 25))
            return;

        if (player->health < 25)
            player->message = GOTMEDINEED;
        else
            player->message = GOTMEDIKIT;
        break;


        // power ups
    case SPR_PINV:
        if (!P_GivePower(player, pw_invulnerability))
            return;
        player->message = GOTINVUL;
        sound = sfx_getpow;
        break;

    case SPR_PSTR:
        if (!P_GivePower(player, pw_strength))
            return;
        player->message = GOTBERSERK;
        if (player->readyweapon != wp_fist)
            player->pendingweapon = wp_fist;
        sound = sfx_getpow;
        break;

    case SPR_PINS:
        if (!P_GivePower(player, pw_invisibility))
            return;
        player->message = GOTINVIS;
        sound = sfx_getpow;
        break;

    case SPR_SUIT:
        if (!P_GivePower(player, pw_ironfeet))
            return;
        player->message = GOTSUIT;
        sound = sfx_getpow;
        break;

    case SPR_PMAP:
        if (!P_GivePower(player, pw_allmap))
            return;
        player->message = GOTMAP;
        sound = sfx_getpow;
        break;

    case SPR_PVIS:
        if (!P_GivePower(player, pw_infrared))
            return;
        player->message = GOTVISOR;
        sound = sfx_getpow;
        break;

        // ammo
    case SPR_CLIP:
        if (special->flags & MF_DROPPED) {
            if (!P_GiveAmmo(player, am_clip, 0))
                return;
        } else {
            if (!P_GiveAmmo(player, am_clip, 1))
                return;
        }
        player->message = GOTCLIP;
        break;

    case SPR_AMMO:
        if (!P_GiveAmmo(player, am_clip, 5))
            return;
        player->message = GOTCLIPBOX;
        break;

    case SPR_ROCK:
        if (!P_GiveAmmo(player, am_misl, 1))
            return;
        player->message = GOTROCKET;
        break;

    case SPR_BROK:
        if (!P_GiveAmmo(player, am_misl, 5))
            return;
        player->message = GOTROCKBOX;
        break;

    case SPR_CELL:
        if (!P_GiveAmmo(player, am_cell, 1))
            return;
        player->message = GOTCELL;
        break;

    case SPR_CELP:
        if (!P_GiveAmmo(player, am_cell, 5))
            return;
        player->message = GOTCELLBOX;
        break;

    case SPR_SHEL:
        if (!P_GiveAmmo(player, am_shell, 1))
            return;
        player->message = GOTSHELLS;
        break;

    case SPR_SBOX:
        if (!P_GiveAmmo(player, am_shell, 5))
            return;
        player->message = GOTSHELLBOX;
        break;

    case SPR_BPAK:
        if (!player->backpack) {
            for (i = 0; i < NUMAMMO; i++)
                player->maxammo[i] *= 2;
            player->backpack = true;
        }
        for (i = 0; i < NUMAMMO; i++)
            P_GiveAmmo(player, static_cast<ammotype_t>(i), 1);
        player->message = GOTBACKPACK;
        break;

        // weapons
    case SPR_BFUG:
        if (!P_GiveWeapon(player, wp_bfg, false))
            return;
        player->message = GOTBFG9000;
        sound = sfx_wpnup;
        break;

    case SPR_MGUN:
        if (!P_GiveWeapon(player, wp_chaingun, special->flags & MF_DROPPED))
            return;
        player->message = GOTCHAINGUN;
        sound = sfx_wpnup;
        break;

    case SPR_CSAW:
        if (!P_GiveWeapon(player, wp_chainsaw, false))
            return;
        player->message = GOTCHAINSAW;
        sound = sfx_wpnup;
        break;

    case SPR_LAUN:
        if (!P_GiveWeapon(player, wp_missile, false))
            return;
        player->message = GOTLAUNCHER;
        sound = sfx_wpnup;
        break;

    case SPR_PLAS:
        if (!P_GiveWeapon(player, wp_plasma, false))
            return;
        player->message = GOTPLASMA;
        sound = sfx_wpnup;
        break;

    case SPR_SHOT:
        if (!P_GiveWeapon(player, wp_shotgun, special->flags & MF_DROPPED))
            return;
        player->message = GOTSHOTGUN;
        sound = sfx_wpnup;
        break;

    case SPR_SGN2:
        if (!P_GiveWeapon(player, wp_supershotgun, special->flags & MF_DROPPED))
            return;
        player->message = GOTSHOTGUN2;
        sound = sfx_wpnup;
        break;

    default: {
        // (The original games stop here; a patch's own pickup without ID24's
        // fields does nothing, as in Woof.)
        static int warned = -1;
        PER_GAME(warned);
        if (warned != special->type) {
            warned = special->type;
            I_Printf("P_TouchSpecialThing: thing %d is no pickup this game knows\n", special->type);
        }
        return;
    }
    }

    // ID24: the thing's own message, sound and flash; and pickups that
    // stay where they are (single player, co-op, deathmatch).
    const mobjinfo_t* info = special->info;
    if (info->pickupmessage)
        player->message = info->pickupmessage;
    if (info->pickupsound >= 0 && info->pickupsound < numsfx)
        sound = info->pickupsound;
    if (special->flags & MF_COUNTITEM)
        player->itemcount++;
    const int stays = G_Session().deathmatch ? MF_ID24_SPECIALSTAYSDM
                      : G_Session().netgame  ? MF_ID24_SPECIALSTAYSCOOP
                                             : MF_ID24_SPECIALSTAYSSINGLE;
    if (!(info->id24flags & stays))
        P_RemoveMobj(special);
    player->bonuscount += info->pickupbonuscount;
    if (player == &players[G_Session().consoleplayer])
        S_StartSound(nullptr, sound);
}


//
// KillMobj
//
static void P_KillMobj(mobj_t* source, mobj_t* target)
{
    mobjtype_t item;
    mobj_t* mo;

    target->flags &= ~(MF_SHOOTABLE | MF_FLOAT | MF_SKULLFLY);

    if (target->type != MT_SKULL)
        target->flags &= ~MF_NOGRAVITY;

    target->flags |= MF_CORPSE | MF_DROPOFF;
    target->height >>= 2;

    // (MBF: a friendly monster's death is no one's kill.)
    const bool countKill = (target->flags & MF_COUNTKILL) && !(target->flags & MF_FRIEND);
    if (source && source->player) {
        // count for intermission
        if (countKill)
            source->player->killcount++;

        if (target->player)
            source->player->frags[target->player - players]++;
    } else if (!G_Session().netgame && countKill) {
        // count all monster deaths,
        // even those caused by other monsters
        players[0].killcount++;
    }

    if (target->player) {
        // count environment kills against you
        if (!source)
            target->player->frags[target->player - players]++;

        target->flags &= ~MF_SOLID;
        target->player->playerstate = PST_DEAD;
        P_DropWeapon(target->player);

        if (target->player == &players[G_Session().consoleplayer] && AM_Active()) {
            // don't die in auto map,
            // switch view prior to dying
            AM_Stop();
        }
    }

    if (target->health < -target->info->spawnhealth && target->info->xdeathstate) {
        P_SetMobjState(target, static_cast<statenum_t>(target->info->xdeathstate));
    } else
        P_SetMobjState(target, static_cast<statenum_t>(target->info->deathstate));
    target->tics -= P_Random() & 3;

    if (target->tics < 1)
        target->tics = 1;

    //	I_StartSound (&actor->r, actor->info->deathsound);


    // Drop stuff: what the thing leaves when it dies (the original games'
    // four droppers, or a patch's Dropped item).
    const int dropped = target->info->droppeditem;
    if (dropped < 0 || dropped >= nummobjtypes)
        return;
    item = static_cast<mobjtype_t>(dropped);

    mo = P_SpawnMobj(target->x, target->y, ONFLOORZ, item);
    mo->flags |= MF_DROPPED; // special versions of items
}


//
// P_DamageMobj
// Damages both enemies and players
// "inflictor" is the thing that caused the damage
//  creature or missile, can be nullptr (slime, etc)
// "source" is the thing to target after taking damage
//  creature or nullptr
// Source and inflictor are the same for melee attacks.
// Source can be nullptr for slime, barrel explosions
// and other environmental stuff.
//
void P_DamageMobj(mobj_t* target, mobj_t* inflictor, mobj_t* source, int damage)
{
    unsigned ang;
    int saved;
    player_t* player;
    fixed_t thrust;
    int temp;

    // (MBF: bouncing things can be pushed and hurt too.)
    if (!(target->flags & (MF_SHOOTABLE | MF_BOUNCES)))
        return; // shouldn't happen...

    if (target->health <= 0)
        return;

    if (target->flags & MF_SKULLFLY) {
        target->momx = target->momy = target->momz = 0;
    }

    player = target->player;
    if (player && G_Session().gameskill == sk_baby)
        damage >>= 1; // take half damage in trainer mode


    // Some close combat weapons should not
    // inflict thrust and push the victim out of reach,
    // thus kick away unless using the chainsaw.
    if (inflictor && !(target->flags & MF_NOCLIP) &&
        (!source || !source->player ||
         !(weaponinfo[source->player->readyweapon].flags & WPF_NOTHRUST))) {
        ang = R_PointToAngle2(inflictor->x, inflictor->y, target->x, target->y);

        thrust = damage * (FRACUNIT >> 3) * 100 / target->info->mass;

        // make fall forwards sometimes
        if (damage < 40 && damage > target->health && target->z - inflictor->z > 64 * FRACUNIT &&
            (P_Random() & 1)) {
            ang += ANG180;
            thrust *= 4;
        }

        ang >>= ANGLETOFINESHIFT;
        target->momx += FixedMul(thrust, finecosine[ang]);
        target->momy += FixedMul(thrust, finesine[ang]);
    }

    // player specific
    if (player) {
        // end of game hell hack
        if (target->subsector->sector->special == 11 && damage >= target->health) {
            damage = target->health - 1;
        }


        // Below certain threshold,
        // ignore damage in GOD mode, or with INVUL power.
        if (damage < 1000 &&
            ((player->cheats & CF_GODMODE) || player->powers[pw_invulnerability])) {
            return;
        }

        if (player->armortype) {
            if (player->armortype == 1)
                saved = damage / 3;
            else
                saved = damage / 2;

            if (player->armorpoints <= saved) {
                // armor is used up
                saved = player->armorpoints;
                player->armortype = 0;
            }
            player->armorpoints -= saved;
            damage -= saved;
        }
        player->health -= damage; // mirror mobj health here for Dave
        if (player->health < 0)
            player->health = 0;

        player->attacker = source;
        player->damagecount += damage; // add damage after armor / invuln

        if (player->damagecount > 100)
            player->damagecount = 100; // teleport stomp does 10k points...

        temp = damage < 100 ? damage : 100;

        if (player == &players[G_Session().consoleplayer])
            I_Tactile(40, 10, 40 + temp * 2);
    }

    // do the damage
    target->health -= damage;
    if (target->health <= 0) {
        P_KillMobj(source, target);
        return;
    }

    bool justhit = false;
    if ((P_Random() < target->info->painchance) && !(target->flags & MF_SKULLFLY)) {
        justhit = true;
        if (!P_Rules().mbf)
            target->flags |= MF_JUSTHIT; // fight back!

        P_SetMobjState(target, static_cast<statenum_t>(target->info->painstate));
    }

    target->reactiontime = 0; // we're awake now...

    // (MBF21: by the arch-vile's flags, and infighting groups: none by
    // default.)
    const int group = mobjinfo[target->type].infighting_group;
    if ((!target->threshold || (target->flags2 & MF2_NOTHRESHOLD)) && source && source != target &&
        !(source->flags2 & MF2_DMGIGNORED) &&
        // (MBF's infighting option: off, monsters only turn on the other side.)
        (!P_Rules().mbf || P_Rules().options.monsterInfighting ||
         ((source->flags ^ target->flags) & MF_FRIEND)) &&
        !(group != IG_DEFAULT && source && group == mobjinfo[source->type].infighting_group)) {
        // MBF: remember the enemy it had, to go back to.
        if (P_Rules().mbf && P_Rules().options.monstersRemember &&
            (!target->lastenemy || target->lastenemy->health <= 0 ||
             (!((target->flags ^ target->lastenemy->flags) & MF_FRIEND) &&
              target->target != source)))
            target->lastenemy = target->target;

        // if not intent on another player,
        // chase after this one
        target->target = source;
        target->threshold = BASETHRESHOLD;
        if (target->state == &states[target->info->spawnstate] && target->info->seestate != S_NULL)
            P_SetMobjState(target, static_cast<statenum_t>(target->info->seestate));
    }

    // MBF: fight back, unless hit by its own side while fighting a friend.
    if (P_Rules().mbf && justhit &&
        (target->target == source || !target->target ||
         !(target->flags & target->target->flags & MF_FRIEND)))
        target->flags |= MF_JUSTHIT;
}

// A game's, gone with it (core/per_game.h).
PER_GAME(clipammo, g_maxammo);

} // namespace engine
