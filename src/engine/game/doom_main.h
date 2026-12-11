// SPDX-License-Identifier: GPL-2.0-or-later
//
// Engine entry point, called by the platform's main() once its services
// have been installed with platform::install().
//
#pragma once

namespace engine {

// Never returns. `nextArguments` (tests): see D_PlayGames.
int run(int argc, char** argv, bool (*nextArguments)(int&, char**&) = nullptr);

} // namespace engine
