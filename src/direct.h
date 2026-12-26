// Optional, not part of the format in script_api.h: loader and scripts also work when only one of them has this.
#pragma once
// Export "pawn2native_direct": amx_Exec for a compiled callback, without the interpreter. With AMX_EXEC_CONT
// it goes on after a pause. Returns the error, or 0, or one of these.
enum { DIRECT_NO = -1, // not a compiled callback, or not a normal moment. Nothing was changed: amx_Exec has to do it
	DIRECT_CONTINUE = -2 }; // the interpreter has to go on from the registers in the AMX, with AMX_EXEC_CONT
// Export "pawn2native_needs_loader": the oldest loader version that can run the script, as LOADER_VERSION.
#define LOADER_VERSION(major, minor, patch) ((major) * 10000 + (minor) * 100 + (patch))
typedef int (*NeedsFn)();
typedef int (*ServerExec)(void *amx, int *result, int index); // the server's amx_Exec, without this in front of it
typedef int (*DirectFn)(void *amx, int *result, int index, ServerExec exec);
