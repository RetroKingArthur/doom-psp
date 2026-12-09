# Custom firmware's KUBridge library (ARK-4, ARK-5, PRO): kuKernelCall, a
# function of ours run in kernel mode (KernelCall.c: the Media Engine's
# kernel calls). The NID is the library's own (its name's SHA-1).
	.set noreorder

#include "pspimport.s"

	IMPORT_START "KUBridge",0x40090000
	IMPORT_FUNC  "KUBridge",0x9060F69D,kuKernelCall
