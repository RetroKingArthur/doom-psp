# Custom firmware's SystemCtrlForUser library (ARK-4, ARK-5, PRO): starting
# a program from the Memory Stick, which a user-mode program may not do with
# sceKernelLoadExec (0x80020149), and finding a kernel function's address
# (KernelCall.c). The NIDs are the library's own (its names' SHA-1).
	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForUser",0x40090000
	IMPORT_FUNC  "SystemCtrlForUser",0x2D10FB28,sctrlKernelLoadExecVSHWithApitype
	IMPORT_FUNC  "SystemCtrlForUser",0x159AF5CC,sctrlHENFindFunction
