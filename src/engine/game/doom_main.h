// SPDX-License-Identifier: GPL-2.0-or-later
//
// Engine entry point, called by the platform's main() once its services
// have been installed with platform::install().
//
#pragma once

namespace engine {

int run(int argc, char** argv);

} // namespace engine
