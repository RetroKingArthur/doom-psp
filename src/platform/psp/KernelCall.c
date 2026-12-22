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

// The controller driver's sceCtrl_driver library:
// sceCtrlSetSpecialButtonCallback, by its NID on 6.60 and later (uOFW) and by
// the SDK's older one.
#define NID_SET_BUTTON_CALLBACK_660 0xDF53E160
#define NID_SET_BUTTON_CALLBACK_OLD 0x5C56C779
#define BUTTON_NOTE                 0x00800000 // the sound button (kernel mode only)
#define NOTE_SLOT                   2          // of the driver's four (0, 1: the system's)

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

// In an interrupt, in kernel mode (the controller driver, at a vertical
// blank where a watched button changed): the sound button's presses and
// releases counted where counts says. Nothing else of ours is read.
static void noteChanged(u32 now, u32 before, void* counts)
{
    volatile unsigned* const c = (volatile unsigned*)counts;
    if ((now ^ before) & BUTTON_NOTE) {
        if (now & BUTTON_NOTE)
            ++c[0];
        else
            ++c[1];
    }
}

typedef int (*SetButtonCallback)(u32 slot, u32 mask, void* callback, void* opt);

// In kernel mode: set (or, with no mask, clear) the slot's callback.
static int setNoteCallback(u32 set, u32 mask, u32 callback, u32 counts)
{
    return ((SetButtonCallback)set)(NOTE_SLOT, mask, (void*)callback, (void*)counts);
}

// In kernel mode: the CPU's profiler registers (0xBC400000, the SDK's
// PspDebugProfilerRegs, 20 words) copied to out, then cleared and counting.
static int takeCounters(u32 out)
{
    volatile u32* const regs = (volatile u32*)0xBC400000;
    u32* const o = (u32*)out;
    for (int i = 0; i < 20; ++i)
        o[i] = regs[i];
    for (int i = 1; i < 20; ++i)
        regs[i] = 0;
    regs[0] = 1;
    __asm__ volatile("sync");
    return 0;
}

int kcounters(unsigned* out)
{
    struct KernelCallArg args = {0};
    args.arg1 = (u32)out;
    return run((void*)takeCounters, &args);
}

int knotewatch(volatile unsigned* counts, int on)
{
    u32 set = sctrlHENFindFunction("sceController_Service", "sceCtrl_driver",
                                   NID_SET_BUTTON_CALLBACK_660);
    if (set == 0)
        set = sctrlHENFindFunction("sceController_Service", "sceCtrl_driver",
                                   NID_SET_BUTTON_CALLBACK_OLD);
    if (set == 0)
        return -1;
    struct KernelCallArg args = {0};
    args.arg1 = set;
    args.arg2 = on ? BUTTON_NOTE : 0;
    args.arg3 = on ? (u32)noteChanged : 0;
    // (Seen past the cache by the interrupt: the kernel's uncached view.)
    args.arg4 = on ? (((u32)counts & 0x1FFFFFFF) | 0xA0000000) : 0;
    return run((void*)setNoteCallback, &args) < 0 ? -1 : 0;
}

// The exception manager's ExceptionManagerForKernel library:
// sceKernelRegisterDefaultExceptionHandler, by the SDK's NID.
#define NID_REGISTER_DEFAULT_EXCEPTION_HANDLER 0x565C0B0E

// Faults of the CPU's that nothing else takes go to handler (CrashHandler.S).
int kexceptionwatch(void (*handler)(void))
{
    const u32 set = sctrlHENFindFunction("sceExceptionManager", "ExceptionManagerForKernel",
                                         NID_REGISTER_DEFAULT_EXCEPTION_HANDLER);
    if (set == 0)
        return -1;
    sceKernelDcacheWritebackAll();
    // (The handler at the kernel's view of our code.)
    return kcall_3((FPCall)set, 0, (void*)((u32)handler | 0x80000000)) < 0 ? -1 : 0;
}

// The board's chips, for the log (PspSystem::systemFacts): the Tachyon (the
// main chip) and the Baryon and Pommel (the system controller and power
// chips); together they tell the motherboard (TA-0xx). By the SDK's NIDs
// (the custom firmware's resolver finds them on 6.xx); 0 each not found.
#define NID_SYSREG_TACHYON 0xE2A5D1EE
#define NID_SYSCON_BARYON  0x7EC5A957
#define NID_SYSCON_POMMEL  0xE7E87741

// In kernel mode: get(out) for the two syscon ones, get() for the sysreg one.
static int readVersions(u32 tachyon, u32 baryon, u32 pommel, u32 out)
{
    u32* const o = (u32*)out;
    if (tachyon)
        o[0] = ((u32(*)(void))tachyon)();
    if (baryon)
        ((int (*)(u32*))baryon)(&o[1]);
    if (pommel)
        ((int (*)(u32*))pommel)(&o[2]);
    return 0;
}

int kboardversions(unsigned* out)
{
    out[0] = out[1] = out[2] = 0;
    const u32 tachyon =
        sctrlHENFindFunction("sceLowIO_Driver", "sceSysreg_driver", NID_SYSREG_TACHYON);
    const u32 baryon =
        sctrlHENFindFunction("sceSYSCON_Driver", "sceSyscon_driver", NID_SYSCON_BARYON);
    const u32 pommel =
        sctrlHENFindFunction("sceSYSCON_Driver", "sceSyscon_driver", NID_SYSCON_POMMEL);
    if (!tachyon && !baryon && !pommel)
        return -1;
    struct KernelCallArg args = {0};
    args.arg1 = tachyon;
    args.arg2 = baryon;
    args.arg3 = pommel;
    args.arg4 = (u32)out;
    return run((void*)readVersions, &args);
}
