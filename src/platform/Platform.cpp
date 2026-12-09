// SPDX-License-Identifier: GPL-2.0-or-later
#include "Platform.h"

namespace platform {

namespace {
Services g_services;
}

void install(const Services& services)
{
    g_services = services;
}

const Services& services()
{
    return g_services;
}

} // namespace platform
