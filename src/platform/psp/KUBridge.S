# Custom firmware's KUBridge library (ARK-4, ARK-5, PRO): kuKernelCall, a
# function of ours run in kernel mode (KernelCall.c: the Media Engine's
# kernel calls), and kuKernelGetModel (the log's model: PspSystem). The
# NIDs are the library's own (their names' SHA-1).
	.set noreorder

#include "pspimport.s"

	IMPORT_START "KUBridge",0x40090000
	IMPORT_FUNC  "KUBridge",0x9060F69D,kuKernelCall
	IMPORT_FUNC  "KUBridge",0x24331850,kuKernelGetModel
