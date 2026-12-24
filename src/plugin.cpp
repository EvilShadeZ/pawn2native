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
static unsigned char *g_code;
static struct Where { ucell at, frm, pri; bool bounds; } g_where; // of the last error
static ucell g_base, g_frame[3], *g_patched, g_original[2]; // see hand_over
static ucell g_back, g_back_end, g_fail, g_fail_end; // the two stubs, normally where IMG says
static const ucell *g_before; // the code without redirects, while the script is being watched
static ucell *g_after;        // the code as it should be now
static bool g_starting;
static ucell g_pawn;          // for run_pawn
static ucell g_heap, g_alt; // what a Pawn function left behind when it returned to compiled code
int pawn2native_attach(void *amx, ExecFn exec, LogFn log);
bool pawn2native_detach(void *amx);
static void take_over();
static AmxCallback g_previous;
enum : ucell { MAGIC = 0x40000000, RETURN = 0x7F000000, FAILED };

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

__attribute__((noinline)) void halt(int code) {
	g_error = code;
	__builtin_longjmp(g_abort, 1);
}

__attribute__((noinline, cold)) void fail(int code, ucell at, ucell frm) {
	SHELL->cip = (cell)at; SHELL->frm = (cell)frm;
	g_where = { at, frm, 0, false };
	halt(code);
}
__attribute__((noinline, cold)) void bad_index(ucell at, ucell frm, ucell index) {
	SHELL->cip = (cell)at; SHELL->frm = (cell)frm;
	g_where = { at, frm, index, true };
	halt(4);
}

// Errors are reported by whoever runs the interpreter, such as crashdetect, from the interpreter's own registers.
// So instead of returning the error, send the interpreter to the instruction that failed: "retn" in the redirect goes
// to the stub at g_fail, "sysreq.c FAILED; retn", with the stack at three prepared cells.
// A failed "bounds" is simply run again. In other places a "halt" is put over the (otherwise unused) original code.
static bool hand_over(int err, ucell base) {
	Where &w = g_where;
	const PublicDef *f = nullptr;
	for (int i = 0; i < ENTRY_COUNT && ENTRIES[i].addr <= w.at; i++) f = &ENTRIES[i];
	if (f && err == 3 && w.at < f->end && f->end + 8 <= (f + 1 < ENTRIES + ENTRY_COUNT ? f[1].addr : IMG.code_size)) w.at = f->end;
	const ucell cells = w.frm - 12; // over the local variables of the function that failed
	auto stub = [&](ucell from, ucell to) { return from && w.at + 8 > from && w.at < to; };
	if (!w.at || err == 12 || !g_fail || !f || !f->fn || w.at < f->end || stub(g_fail, g_fail_end) ||
		stub(g_back, g_back_end) || (cell)cells < (cell)HEA + 8 || w.frm > base) return false;
	if (!w.bounds) {
		ucell *c = (ucell *)(g_code + w.at);
		g_patched = c; g_original[0] = c[0]; g_original[1] = c[1];
		c[0] = *(ucell *)g_code; c[1] = (ucell)err; // every script starts with "halt 0"
	}
	M(cells) = w.frm; M(cells + 4) = w.at; M(cells + 8) = 0;
	g_base = base;
	for (int i = 0; i < 3; i++) g_frame[i] = M(base + i * 4);
	M(base + 4) = g_fail; M(base + 8) = cells - base - 12; // "retn" removes this many bytes of arguments
	return true;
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
// g_back, which reports the heap position and ends this amx_Exec.
Regs interpret(ucell addr, ucell stk) {
	AMX *amx = SHELL;
	const cell reset_stk = amx->reset_stk, reset_hea = amx->reset_hea, cip = amx->cip;
	const ucell back = M(stk), frm = M(stk - 4);
	M(stk) = g_back;
	amx->hea = amx->reset_hea = (cell)HEA; amx->stk = amx->reset_stk = (cell)stk;
	amx->frm = (cell)frm; amx->cip = (cell)addr; amx->pri = amx->alt = 0;
	cell result = 0;
	g_heap = HEA; g_alt = 0;
	int err = g_exec(amx, &result, -2); // AMX_EXEC_CONT
	amx->reset_stk = reset_stk; amx->reset_hea = reset_hea;
	if (err) fail(err, back - 8, frm); // at the "call"
	amx->cip = cip;
	HEA = g_heap;
	return { (ucell)result, g_alt };
}

ucell flags() { return (ucell)SHELL->flags; }

static void restore_error() {
	if (g_patched) { g_patched[0] = g_original[0]; g_patched[1] = g_original[1]; g_patched = nullptr; }
}
static ucell entry_end(int i) { return i + 1 < ENTRY_COUNT ? ENTRIES[i + 1].addr : IMG.code_size; }
static ucell redirect_size() { return IMG.sysreq_n ? 20 : 16; }

static void write_stubs() {
	ucell sysreq_c = *(ucell *)(g_code + IMG.sysreq_at), retn = *(ucell *)(g_code + IMG.retn_at);
	if (g_before) { sysreq_c = g_before[IMG.sysreq_at / 4]; retn = g_before[IMG.retn_at / 4]; }
	if (g_back) {
		ucell *c = (ucell *)(g_code + g_back);
		*c++ = sysreq_c; *c++ = RETURN;
		if (IMG.sysreq_n) *c++ = 0;
		*c++ = *(ucell *)g_code; *c++ = 0; // every script starts with "halt 0"
		while (c < (ucell *)(g_code + g_back_end)) *c++ = retn;
	}
	if (g_fail) {
		ucell *c = (ucell *)(g_code + g_fail);
		*c++ = sysreq_c; *c++ = FAILED;
		if (IMG.sysreq_n) *c++ = 0;
		while (c < (ucell *)(g_code + g_fail_end)) *c++ = retn;
	}
}

// Libraries can change the script's code while it starts, to hook a function for example. Compiled code would not notice.
// So for a moment the code is compared with how it should be, and a function that was changed runs as Pawn again. So do
// the compiled functions that call it, because they call each other directly. This way nothing has to be checked in a call.
#define M_CODE(at) (*(ucell *)(g_code + (at)))
static void to_pawn(int i) { // puts the original code back, but keeps what the library changed
	for (ucell a = ENTRIES[i].addr; a < entry_end(i); a += 4) {
		if (M_CODE(a) == g_after[a / 4]) M_CODE(a) = g_before[a / 4];
		g_after[a / 4] = M_CODE(a);
	}
	CHANGED[i] = 2; // done
}
static bool move_stubs() { // out of a function that runs as Pawn
	bool moved = false;
	for (int i = 0; i < ENTRY_COUNT; i++) {
		auto inside = [&](ucell at) { return CHANGED[i] && at >= ENTRIES[i].addr && at < entry_end(i); };
		if (inside(g_back) || inside(g_fail)) moved = true;
	}
	if (!moved) return true;
	const ucell room = redirect_size() + 4;
	for (int i = 0; i < ENTRY_COUNT; i++) {
		if (!ENTRIES[i].fn || CHANGED[i] || ENTRIES[i].end + room * 2 > entry_end(i)) continue;
		const ucell old[][2] = { { g_back, g_back_end }, { g_fail, g_fail_end } };
		for (auto &place : old) // back to normal there
			for (ucell a = place[0]; a < place[1]; a += 4)
				if (M_CODE(a) == g_after[a / 4]) M_CODE(a) = g_after[a / 4] = g_before[a / 4];
		g_back = ENTRIES[i].end; g_back_end = g_fail = g_back + room; g_fail_end = g_fail + room;
		write_stubs();
		memcpy((unsigned char *)g_after + g_back, g_code + g_back, room * 2);
		return true;
	}
	return false;
}
static void mark_changed() {
	const ucell *now = (const ucell *)g_code;
	if (!memcmp(now, g_after, IMG.code_size)) return;
	int changed = 0, first = -1, marked = 0;
	for (int i = 0; i < ENTRY_COUNT; i++) {
		if (CHANGED[i] || !memcmp(now + ENTRIES[i].addr / 4, g_after + ENTRIES[i].addr / 4, entry_end(i) - ENTRIES[i].addr)) continue;
		// Functions that were in Pawn anyway don't matter: nothing is compiled that depends on their code.
		bool compiled = ENTRIES[i].fn != nullptr;
		for (int c = 0; c < CALL_COUNT && !compiled; c++) compiled = CALLS[c].callee == (ucell)i;
		if (!compiled) continue;
		if (!changed++) first = i;
		CHANGED[i] = 1;
	}
	if (!changed) return;
	if (script_image) { // --embed leaves out the Pawn code of compiled functions
		logprintf("[pawn2native] " SCRIPT_NAME ": ERROR: a library changed '%s' while the script started. That does not work with --embed, build it without", ENTRIES[first].name);
		g_before = nullptr;
		return;
	}
	for (bool more = true; more;) {
		more = false;
		for (int c = 0; c < CALL_COUNT; c++)
			if (CHANGED[CALLS[c].callee] && !CHANGED[CALLS[c].caller]) CHANGED[CALLS[c].caller] = 1, more = true;
	}
	if (!move_stubs()) { // no compiled function is left to put them in
		for (int i = 0; i < ENTRY_COUNT; i++) if (!CHANGED[i]) CHANGED[i] = 1;
		g_starting = false;
	}
	for (int i = 0; i < ENTRY_COUNT; i++) marked += CHANGED[i] != 0;
	logprintf("[pawn2native] " SCRIPT_NAME ": a library changed %d functions while the script started ('%s'). With the functions that call them, %d now run as Pawn",
		changed, ENTRIES[first].name, marked);
}
static Regs run_pawn(ucell stk) { return interpret(g_pawn, stk); }

static int callback(AMX *amx, cell index, cell *result, const cell *params) {
	if ((ucell)index < MAGIC) return g_previous(amx, index, result, params);
	if ((ucell)index == RETURN) {
		g_heap = (ucell)amx->hea; g_alt = (ucell)amx->alt;
		return 0; // *result still holds the return value, "halt 0" comes next
	}
	if ((ucell)index == FAILED) {
		for (int i = 0; i < 3; i++) M(g_base + i * 4) = g_frame[i];
		*result = (cell)g_where.pri;
		return 0;
	}
	restore_error();
	const int number = index - MAGIC;
	const PublicDef &entry = ENTRIES[number];
	bool pawn = false;
	if (__builtin_expect(g_starting, 0)) {
		if (!g_abort) mark_changed();
		pawn = g_starting && g_before && CHANGED[number];
	}
	ucell stk = (ucell)amx->stk, base = stk + IMG.sysreq_n * 4; // sysreq.n pushed one more cell
	cell frm = amx->frm, cip = amx->cip;
	HEA = (ucell)amx->hea;
	ucell top = M(stk), saved = M(base); // the caller's frame, pushed by "proc", which the compiled function uses too
	int err;
	if (pawn) {
		// The interpreter still needs the redirect that it is in, so it is only gone during the call. See pawn2native_watch.
		ucell redirect[5], back = M(base + 4);
		const ucell size = redirect_size();
		memcpy(redirect, g_code + entry.addr, size);
		for (ucell a = entry.addr; a < entry.end; a += 4) if (M_CODE(a) == g_after[a / 4]) M_CODE(a) = g_before[a / 4];
		g_pawn = entry.addr;
		err = enter(run_pawn, base + 4, result);
		memcpy(g_code + entry.addr, redirect, size);
		M(base + 4) = back;
	} else err = enter(entry.fn, base + 4, result);
	M(base) = saved; M(stk) = top;
	amx->hea = (cell)HEA; amx->stk = (cell)stk;
	if (err == 12) logprintf("[pawn2native] " SCRIPT_NAME ": '%s' tried to pause inside compiled code, add its native to YIELDS", entry.name);
	else if (err) logprintf("[pawn2native] " SCRIPT_NAME ": '%s' stopped with error %d", entry.name, err);
	if (err && !hand_over(err, base)) return err; // cip still says where
	amx->frm = frm; amx->cip = cip; amx->error = 0;
	return 0;
}

extern "C" EXPORT const CompiledScriptApi *pawn2native_script() {
	static const CompiledScriptApi api = { PAWN2NATIVE_API, SCRIPT_NAME, SOURCE_CRC, script_image, pawn2native_attach, pawn2native_detach };
	return &api;
}

bool pawn2native_detach(void *amx) {
	if (amx != SHELL) return false;
	SHELL = nullptr;
	g_before = nullptr; g_starting = false;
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
	g_code = amx->base + h[0];
	g_patched = nullptr;
	g_before = nullptr; g_starting = false;
	g_back = IMG.back_at; g_back_end = IMG.back_end; g_fail = IMG.fail_at; g_fail_end = IMG.fail_end;
	for (int i = 0; i < ENTRY_COUNT; i++) CHANGED[i] = 0;
	if (LATE) log("[pawn2native] " SCRIPT_NAME ": rewrites itself while it starts, compiled code takes over after that");
	else take_over();
	return 1;
}
// For scripts that rewrite themselves: called once they have started, with a copy of the code from before that.
extern "C" EXPORT void pawn2native_start(const void *before) {
	if (!LATE || !SHELL) return;
	const ucell *now = (const ucell *)g_code, *old = (const ucell *)before;
	int changed = 0;
	for (int i = 0; i < ENTRY_COUNT; i++) {
		const ucell end = i + 1 < ENTRY_COUNT ? ENTRIES[i + 1].addr : IMG.code_size;
		CHANGED[i] = 0;
		for (ucell a = ENTRIES[i].addr / 4; a < end / 4; a++) if (now[a] != old[a]) CHANGED[i] = 1;
		changed += CHANGED[i];
		const ucell stubs[] = { IMG.back_at, IMG.fail_at };
		for (ucell stub : stubs)
			if (CHANGED[i] && stub >= ENTRIES[i].addr && stub < end) {
				logprintf("[pawn2native] " SCRIPT_NAME ": rewrote a function that is needed to connect compiled code, everything stays in Pawn");
				return;
			}
	}
	logprintf("[pawn2native] " SCRIPT_NAME ": %d functions were rewritten and stay in Pawn", changed);
	take_over();
}
// For all other scripts. The loader calls this right after attach (tick 0), then in the first ticks, and at the end
// without the copies. Before the first tick, callback() looks for changes too, so that hooks work from the start.
extern "C" EXPORT void pawn2native_watch(const void *before, void *after, int tick) {
	if (LATE || !SHELL) return;
	if (!before) { g_before = nullptr; return; }
	if (!tick) {
		g_before = (const ucell *)before; g_after = (ucell *)after;
		memcpy(after, g_code, IMG.code_size);
		g_starting = true;
		return;
	}
	if (!g_before) return;
	restore_error();
	mark_changed();
	g_starting = false;
	if (g_before) for (int i = 0; i < ENTRY_COUNT; i++) if (CHANGED[i] == 1) to_pawn(i);
}
static void take_over() {
	AMX *amx = SHELL;
	unsigned char *code = g_code;
	// amx_Init may have rewritten opcodes to handler addresses, so copy them from existing code
	ucell proc = *(ucell *)(code + IMG.proc_at);
	ucell sysreq_c = *(ucell *)(code + IMG.sysreq_at), retn = *(ucell *)(code + IMG.retn_at);
	int done = 0, callbacks = 0, left = 0;
	for (int i = 0; i < ENTRY_COUNT; i++) {
		if (!ENTRIES[i].fn || (LATE && CHANGED[i])) { left++; continue; }
		ucell *c = (ucell *)(code + ENTRIES[i].addr);
		*c++ = proc; *c++ = sysreq_c; *c++ = MAGIC + i;
		if (IMG.sysreq_n) *c++ = 0;
		// up to the next instruction, for libraries that scan the script's code
		for (*c++ = retn; c < (ucell *)(code + ENTRIES[i].end);) *c++ = retn;
		done++;
		callbacks += ENTRIES[i].named;
	}
	write_stubs();
	g_previous = amx->callback;
	amx->callback = callback;
	logprintf("[pawn2native] " SCRIPT_NAME ": compiled code active: %d functions (%d callbacks), %d left in Pawn", done, callbacks, left);
}
