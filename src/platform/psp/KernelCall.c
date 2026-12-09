// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Media Engine library's kernel calls (third_party/psp-me-core's
// kernel/kcall.h: kcall_2, kcall_3, kinit), done through the custom
// firmware's kernel bridge (KUBridge's kuKernelCall: ARK-4, ARK-5, PRO)
// rather than a kernel module of our own (kcall.prx, written to the Memory
// Stick and loaded at each start). kuKernelCall runs a function of ours in
// kernel mode; these are those functions, and the calls that use them.
// Used at start only (the Media Engine started, its sleep and wake hooked):
// each bridge call flushes the whole CPU cache, and ~90 a second (waking the
// Media Engine for each block, before it woke itself) crashed the game.
// Without the bridge (other firmware) every call fails: the game plays
// without sound, and the log says why.
//
#include "kernel/kcall.h"

#include <pspkernel.h>
#include <pspsysevent.h>

// KUBridge (KUBridge.S): runs func(arg1..arg12) in kernel mode; its 64-bit
// result in ret1 (low) and ret2.
struct KernelCallArg
{
    u32 arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8, arg9, arg10, arg11, arg12;
    u32 ret1, ret2;
};
int kuKernelCall(void* func, struct KernelCallArg* args);
// SystemCtrlForUser (SystemCtrlForUser.S): a kernel function's address, by
// its module, library and NID.
u32 sctrlHENFindFunction(const char* module, const char* library, u32 nid);

// The system memory manager's sceSysEventForKernel library (the name it
// exports it by): sceKernelReferSysEventHandler, by the SDK's NID.
#define NID_REFER_SYS_EVENT_HANDLER 0x68D55505

// In kernel mode: the function at addr (its address with the segment
// wanted, kcall's seg: the kernel's cached view of our code).
static int callAt(u32 addr)
{
    return ((FCall)addr)();
}

static int callAtWith(u32 addr, u32 param)
{
    return ((FPCall)addr)((void*)param);
}

// In kernel mode: the Media Engine's system event handler ("..MeR..",
// its sleep and wake) made `handler`.
static int hookMeEvents(u32 handler, u32 refer)
{
    PspSysEventHandler* seh = ((PspSysEventHandler * (*)(void)) refer)();
    while (seh != NULL) {
        if (seh->name[3] == 'M' && seh->name[4] == 'e' && seh->name[5] == 'R') {
            seh->handler = (PspSysEventHandlerFunc)handler;
            return 0;
        }
        seh = seh->next;
    }
    return -1;
}

static int run(void* func, struct KernelCallArg* args)
{
    // (What the function runs may be code just written: kcall.prx cleared
    // the instruction cache first too.)
    sceKernelIcacheInvalidateAll();
    if (kuKernelCall(func, args) < 0)
        return -1;
    return (int)args->ret1;
}

int kcall_2(FCall const func, const unsigned int seg)
{
    struct KernelCallArg args = {0};
    args.arg1 = seg | (u32)func;
    return run((void*)callAt, &args);
}

int kcall_3(FPCall const func, const unsigned int seg, void* const param)
{
    struct KernelCallArg args = {0};
    args.arg1 = seg | (u32)func;
    args.arg2 = (u32)param;
    return run((void*)callAtWith, &args);
}

int kinit(const void* const handler)
{
    const u32 refer = sctrlHENFindFunction("sceSystemMemoryManager", "sceSysEventForKernel",
                                           NID_REFER_SYS_EVENT_HANDLER);
    if (refer == 0)
        return -1;
    struct KernelCallArg args = {0};
    args.arg1 = (u32)handler;
    args.arg2 = refer;
    return run((void*)hookMeEvents, &args);
}
