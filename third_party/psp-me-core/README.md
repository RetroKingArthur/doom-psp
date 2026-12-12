# psp-me-core (vendored)

Media Engine support for running our audio mixing on the PSP's second CPU.

- Source: https://github.com/mcidclan/psp-media-engine-custom-core
- Commit: 0668e97 (2026-11-20)
- Author: mcidclan (m-c/d), MIT License, see `LICENSE.md`
- Only the files this project uses are included.

Built by the top-level `CMakeLists.txt` (PSP builds only). Two changes from
upstream. `me-core.h`: the Media Engine clears its caches' tags before it uses
them, as the system's own start does (after a sleep they hold anything). And
no kernel helper module (upstream's `kernel/main.c`, built as
`kcall.prx` and written next to the EBOOT to be loaded). Its three calls,
declared in `kernel/kcall.h` (`kcall_2`, `kcall_3`, `kinit`), are made at
start through the custom firmware's kernel bridge instead
(`src/platform/psp/KernelCall.c`: ARK-4, ARK-5, PRO). So `me-lib.c`,
`me-lib.h` and `me-core-custom.c` lose the module's loader, and the rest
of the files are as upstream wrote them.
