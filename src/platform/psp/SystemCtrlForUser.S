# Custom firmware's SystemCtrlForUser library (ARK-4, ARK-5, PRO): finding a
# kernel function's address (KernelCall.c), and starting a program from the
# Memory Stick (PspSystem::startProgram: UPDATE's RESTART NOW), and its
# versions (the log: PspSystem::systemFacts). The NIDs are
# the library's own (their names' SHA-1).
	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForUser",0x40090000
	IMPORT_FUNC  "SystemCtrlForUser",0x159AF5CC,sctrlHENFindFunction
	IMPORT_FUNC  "SystemCtrlForUser",0x2D10FB28,sctrlKernelLoadExecVSHWithApitype
	IMPORT_FUNC  "SystemCtrlForUser",0x1090A2E1,sctrlHENGetVersion
	IMPORT_FUNC  "SystemCtrlForUser",0x5328B431,sctrlHENGetMinorVersion
	IMPORT_FUNC  "SystemCtrlForUser",0xB47C9D77,sctrlSEGetVersion
