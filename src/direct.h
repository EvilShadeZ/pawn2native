// Optional, not part of the format in script_api.h: loader and scripts also work when only one of them has this.
#pragma once
// The loader's version, only for us. Raise it by 1 in every release where the loader has changed. The compiler writes it into every
// script as the loader that the script expects: export "pawn2native_expects_loader". A loader that is older than that, but not older
// than PAWN2NATIVE_API in script_api.h, tries the script anyway.
enum { LOADER_VERSION = 4 };
typedef int (*ExpectsFn)();
// Export "pawn2native_direct": amx_Exec for a compiled callback, without the interpreter. With AMX_EXEC_CONT
// it goes on after a pause. Returns the error, or 0, or one of these.
enum { DIRECT_NO = -1, // not a compiled callback, or not a normal moment. Nothing was changed: amx_Exec has to do it
	DIRECT_CONTINUE = -2 }; // the interpreter has to go on from the registers in the AMX, with AMX_EXEC_CONT
typedef int (*ServerExec)(void *amx, int *result, int index); // the server's amx_Exec, without this in front of it
typedef int (*DirectFn)(void *amx, int *result, int index, ServerExec exec);
