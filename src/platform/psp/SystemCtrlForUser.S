# Custom firmware's SystemCtrlForUser library (ARK-4, ARK-5, PRO): finding a
# kernel function's address (KernelCall.c). The NID is the library's own (its
# name's SHA-1).
	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForUser",0x40090000
	IMPORT_FUNC  "SystemCtrlForUser",0x159AF5CC,sctrlHENFindFunction
