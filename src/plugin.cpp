// Connects the translated script to the real server: as a file in the scripts folder,
// opened by loader.cpp.
// Each function in the loaded .amx gets its first instructions replaced with
// "proc; sysreq.c MAGIC+n; retn", so whenever the server or interpreted code runs it, the compiled version runs
// instead, on the script's own memory and with its own AMX pointer.
// No libc headers: this builds with -m32 without g++-multilib.
#include "runtime.h"
#include "script_api.h"
#ifndef SCRIPT_NAME
#define SCRIPT_NAME "script"
#endif

unsigned char *D;
ucell HEA;
AMX *SHELL;
NativeDef *NATIVE_TABLE;
static void **g_abort;
static int g_error;
static LogFn logprintf;
static ExecFn g_exec;
static ucell g_heap, g_alt; // what a Pawn function left behind when it returned to compiled code
int pawn2native_attach(void *amx, ExecFn exec, LogFn log);
bool pawn2native_detach(void *amx);
static AmxCallback g_previous;
enum : ucell { MAGIC = 0x40000000, RETURN = 0x7F000000 };

__attribute__((noinline)) void halt(int code) {
	g_error = code;
	__builtin_longjmp(g_abort, 1);
}

static __attribute__((noinline)) int enter(PublicFn fn, ucell stk, cell *result) {
	void *env[5];
	void **outer = g_abort;
	g_abort = env;
	int err = 0;
	if (__builtin_setjmp(env)) err = g_error;
	else *result = (cell)fn(stk).pri;
	g_abort = outer;
	return err;
}

// The other direction: the interpreter runs the function on the same stack. It returns to the little stub at
// IMG.back_at, which reports the heap position and ends this amx_Exec.
Regs interpret(ucell addr, ucell stk) {
	AMX *amx = SHELL;
	const cell reset_stk = amx->reset_stk, reset_hea = amx->reset_hea, cip = amx->cip;
	M(stk) = IMG.back_at;
	amx->hea = amx->reset_hea = (cell)HEA; amx->stk = amx->reset_stk = (cell)stk;
	amx->frm = (cell)M(stk - 4); amx->cip = (cell)addr; amx->pri = amx->alt = 0;
	cell result = 0;
	g_heap = HEA; g_alt = 0;
	int err = g_exec(amx, &result, -2); // AMX_EXEC_CONT
	amx->reset_stk = reset_stk; amx->reset_hea = reset_hea; amx->cip = cip;
	if (err) halt(err);
	HEA = g_heap;
	return { (ucell)result, g_alt };
}

ucell flags() { return (ucell)SHELL->flags; }

static int callback(AMX *amx, cell index, cell *result, const cell *params) {
	if ((ucell)index < MAGIC) return g_previous(amx, index, result, params);
	if ((ucell)index == RETURN) {
		g_heap = (ucell)amx->hea; g_alt = (ucell)amx->alt;
		return 0; // *result still holds the return value, "halt 0" comes next
	}
	const PublicDef &entry = ENTRIES[(ucell)index - MAGIC];
	ucell stk = (ucell)amx->stk, base = stk + IMG.sysreq_n * 4; // sysreq.n pushed one more cell
	cell frm = amx->frm;
	HEA = (ucell)amx->hea;
	ucell top = M(stk), saved = M(base); // the caller's frame, pushed by "proc", which the compiled function uses too
	int err = enter(entry.fn, base + 4, result);
	M(base) = saved; M(stk) = top;
	amx->hea = (cell)HEA; amx->stk = (cell)stk; amx->frm = frm;
	if (err == 12) logprintf("[pawn2native] " SCRIPT_NAME ": '%s' tried to pause inside compiled code, add its native to YIELDS", entry.name);
	else if (err) logprintf("[pawn2native] " SCRIPT_NAME ": '%s' stopped with error %d", entry.name, err);
	return err;
}

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#define HIDDEN
// The entry point Windows expects in every DLL. There is nothing to set up.
extern "C" int __stdcall DllMainCRTStartup(void *, unsigned, void *) { return 1; }
#else
#define EXPORT __attribute__((visibility("default")))
#define HIDDEN __attribute__((visibility("hidden")))
#endif
#ifdef EMBED
extern "C" HIDDEN const unsigned char script_image[];
#else
static const unsigned char *const script_image = nullptr;
#endif
extern "C" EXPORT const CompiledScriptApi *pawn2native_script() {
	static const CompiledScriptApi api = { PAWN2NATIVE_API, SCRIPT_NAME, SOURCE_CRC, script_image, pawn2native_attach, pawn2native_detach };
	return &api;
}

bool pawn2native_detach(void *amx) {
	if (amx != SHELL) return false;
	SHELL = nullptr;
	return true;
}
int pawn2native_attach(void *script, ExecFn exec, LogFn log) {
	AMX *amx = (AMX *)script;
	g_exec = exec;
	logprintf = log;
	const cell *h = (const cell *)(amx->base + 12); // cod dat hea stp cip publics natives libraries
	unsigned char *data = amx->data ? amx->data : amx->base + h[1];
	if (SHELL || (ucell)(h[1] - h[0]) != IMG.code_size || (ucell)(h[2] - h[1]) != IMG.data_size) {
		return 0;
	}
	ucell hash = 2166136261u;
	for (ucell i = 0; i < IMG.data_size; i += 4) hash = (hash ^ *(ucell *)(data + i)) * 16777619u;
	if (hash != IMG.data_hash) return 0;
	for (int i = 0; i < ENTRY_COUNT; i++) { // never redirect twice, for example when an old component is still installed
		const ucell *c = (const ucell *)(amx->base + h[0] + ENTRIES[i].addr);
		if (!ENTRIES[i].fn || c[2] != MAGIC + i) continue;
		log("[pawn2native] " SCRIPT_NAME ": another component already runs this script. Remove the old one from components/");
		return 0;
	}
	SHELL = amx; D = data;
	NATIVE_TABLE = (NativeDef *)(amx->base + h[6]);
	unsigned char *code = amx->base + h[0];
	// amx_Init may have rewritten opcodes to handler addresses, so copy them from existing code
	ucell proc = *(ucell *)(code + IMG.proc_at);
	ucell sysreq_c = *(ucell *)(code + IMG.sysreq_at), retn = *(ucell *)(code + IMG.retn_at);
	int done = 0, callbacks = 0, left = 0;
	for (int i = 0; i < ENTRY_COUNT; i++) {
		if (!ENTRIES[i].fn) { left++; continue; }
		ucell *c = (ucell *)(code + ENTRIES[i].addr);
		*c++ = proc; *c++ = sysreq_c; *c++ = MAGIC + i;
		if (IMG.sysreq_n) *c++ = 0;
		// up to the next instruction, for libraries that scan the script's code
		for (*c++ = retn; c < (ucell *)(code + ENTRIES[i].end);) *c++ = retn;
		done++;
		callbacks += ENTRIES[i].named;
	}
	if (IMG.back_at) {
		ucell *c = (ucell *)(code + IMG.back_at);
		*c++ = sysreq_c; *c++ = RETURN;
		if (IMG.sysreq_n) *c++ = 0;
		*c++ = *(ucell *)code; *c++ = 0; // every script starts with "halt 0"
		while (c < (ucell *)(code + IMG.back_end)) *c++ = retn;
	}
	g_previous = amx->callback;
	amx->callback = callback;
	logprintf("[pawn2native] " SCRIPT_NAME ": compiled code active: %d functions (%d callbacks), %d left in Pawn", done, callbacks, left);
	return 1;
}
