// SPDX-License-Identifier: GPL-2.0-or-later
#include "VitaGpu.h"

#include <vita2d.h>

namespace vita::gpu {

namespace {
bool g_started = false;
} // namespace

void init()
{
    if (g_started)
        return;
    vita2d_init();
    vita2d_set_clear_color(0xff000000u);
    g_started = true;
}

void runDialog(const std::function<bool()>& open)
{
    init();
    while (open()) {
        vita2d_start_drawing();
        vita2d_clear_screen();
        vita2d_end_drawing();
        // (Between the scene's end and the swap: the dialog drawn over it.)
        vita2d_common_dialog_update();
        vita2d_swap_buffers();
    }
}

} // namespace vita::gpu
