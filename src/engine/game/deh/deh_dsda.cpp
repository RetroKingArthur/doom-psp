// SPDX-License-Identifier: GPL-2.0-or-later
//
// DSDA-Doom's fields.
//
#include "game/deh/deh_fields.h"

namespace engine::deh {

namespace {

const Field<mobjinfo_t> kThings[] = {
    // The colour of the blood it sheds (1-8; 0 and anything else red, as
    // DSDA-Doom takes them).
    {"blood color", Takes::Number,
     [](mobjinfo_t& thing, long value) {
         thing.bloodcolor = value >= 1 && value <= 8 ? static_cast<int>(value) : 0;
     }},
};

} // namespace

const Standard kDsda = {"DSDA-Doom", kThings};

} // namespace engine::deh
