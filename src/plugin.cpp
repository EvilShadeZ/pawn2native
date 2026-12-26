// Connects the translated script to the real server: as a file in the scripts folder,
// opened by loader.cpp.
// Each function in the loaded .amx gets its first instructions replaced with
// "proc; sysreq.c MAGIC+n; retn", so whenever the server or interpreted code runs it, the compiled version runs
// instead, on the script's own memory and with its own AMX pointer.
// No libc headers: this builds with -m32 without g++-multilib.
#include "runtime.h"
#include "script_api.h"
#include "direct.h"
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
static bool g_hooked; // the loader sends every amx_Exec to pawn2native_direct first
static void *g_debug;  // the script's debug hook, normally
static unsigned long g_thread;
static ucell g_proc, g_sysreq; // these instructions as the server stores them
static struct Where { ucell at, frm, pri; bool rerun; ucell stk; } g_where; // of the last error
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
enum { SLEEP = 12, GENERAL = 27, PAUSED = 2000, SLEEPS }; // our own: a native paused the script, or a "sleep" statement

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#define HIDDEN
// The entry point Windows expects in every DLL. There is nothing to set up.
extern "C" int __stdcall DllMainCRTStartup(void *, unsigned, void *) { return 1; }
#else
#define EXPORT __attribute__((visibility("default")))
#define HIDDEN __attribute__((visibility("hidden")))
#endif
static inline unsigned long this_thread() {
	unsigned long id;
#ifdef _WIN32
	__asm__("movl %%fs:0x18, %0" : "=r"(id));
#else
	__asm__("movl %%gs:0, %0" : "=r"(id));
#endif
	return id;
}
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
	g_where = { at, frm, 0, false, frm };
	halt(code);
}
__attribute__((noinline, cold)) void native_error(ucell result, ucell at, ucell frm) {
	if (SHELL->error != SLEEP) fail(SHELL->error, at, frm);
	g_where.pri = result; // everything else is in the AMX already
	halt(PAUSED);
}
__attribute__((noinline, cold)) void sleep_at(ucell at, ucell frm, ucell stk, ucell pri) {
	SHELL->cip = (cell)at; SHELL->frm = (cell)frm;
	g_where = { at, frm, pri, true, stk };
	halt(SLEEPS);
}
__attribute__((noinline, cold)) void bad_index(ucell at, ucell frm, ucell index) {
	SHELL->cip = (cell)at; SHELL->frm = (cell)frm;
	g_where = { at, frm, index, true, frm };
	halt(4);
}

// Errors are reported by whoever runs the interpreter, such as crashdetect, from the interpreter's own registers.
// So instead of returning the error, send the interpreter to the instruction that failed: "retn" in the redirect goes
// to the stub at g_fail, "sysreq.c FAILED; retn", with the stack at three prepared cells.
// A failed "bounds" is simply run again, and so is a "sleep". In other places a "halt" is put over the (otherwise unused) original code.
static int entry_at(ucell at) {
	int low = 0, high = ENTRY_COUNT;
	while (high - low > 1) { int mid = (low + high) / 2; (ENTRIES[mid].addr <= at ? low : high) = mid; }
	return low;
}
static void restore_error();
// Makes sure that the instruction at g_where fails in the interpreter too. Not possible if its Pawn code isn't there.
static bool fail_again(int err, ucell base) {
	Where &w = g_where;
	const PublicDef *f = nullptr;
	for (int i = 0; i < ENTRY_COUNT && ENTRIES[i].addr <= w.at; i++) f = &ENTRIES[i];
	if (f && err == 3 && w.at < f->end && f->end + 8 <= (f + 1 < ENTRIES + ENTRY_COUNT ? f[1].addr : IMG.code_size)) w.at = f->end;
	if (!w.rerun && HELD[entry_at(w.at)]) return false; // its Pawn code is in use, so leave it alone
	auto stub = [&](ucell from, ucell to) { return from && w.at + 8 > from && w.at < to; };
	if (!w.at || !f || !f->fn || w.at < f->end || stub(g_fail, g_fail_end) || stub(g_back, g_back_end) || w.frm > base) return false;
	if (!w.rerun) {
		restore_error(); // an error can stop several functions in a row, each in its own amx_Exec
		ucell *c = (ucell *)(g_code + w.at);
		g_patched = c; g_original[0] = c[0]; g_original[1] = c[1];
		c[0] = *(ucell *)g_code; c[1] = (ucell)err; // every script starts with "halt 0"
	}
	return true;
}
static bool hand_over(int err, ucell base) {
	Where &w = g_where;
	const ucell cells = w.stk - 12; // over the local variables of the function that failed, or below the stack of one that sleeps
	if (!g_fail || (cell)cells < (cell)HEA + 8 || !fail_again(err, base)) return false;
	M(cells) = w.frm; M(cells + 4) = w.at; M(cells + 8) = 0;
	g_base = base;
	for (int i = 0; i < 3; i++) g_frame[i] = M(base + i * 4);
	M(base + 4) = g_fail; M(base + 8) = cells - base - 12; // "retn" removes this many bytes of arguments
	return true;
}

// The script pauses inside compiled code. The Pawn stack is the same as in the interpreter, return addresses included, so
// it can continue there: that needs the Pawn code of every function on the stack, without a redirect or stub in the way.
// Nothing here depends on which native did it. Returns the function that can't continue, or null.
static const char *blocked(ucell at, ucell frm, ucell base) {
	for (;; at = M(frm + 4), frm = M(frm)) {
		const int i = entry_at(at);
		const PublicDef &e = ENTRIES[i];
		auto here = [&](ucell stub) { return stub && stub >= e.addr && entry_at(stub) == i; };
		if (RESUMES[i] < (script_image ? 2 : 1) || (e.fn && at < e.end) || here(g_back) || here(g_fail)) return e.name;
		if (!g_hooked) HELD[i] = true; // else only when the interpreter really continues there, see hold()
		if (frm >= base) break;
	}
	return nullptr;
}
// Whether this runs in an interpreter that compiled code started, see interpret(). The pause would end there.
static bool nested(ucell frm) {
	for (ucell next; frm < IMG.stack_top; frm = next) {
		if (!M(frm + 4)) return false;
		if (M(frm + 4) == g_back) return true;
		next = M(frm);
		if (next <= frm) return false;
	}
	return false;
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

Regs call_address(ucell addr, ucell stk) {
	if (addr <= IMG.code_size - 12) {
		const ucell *c = (const ucell *)(g_code + addr); // a redirect says which function it is
		const ucell number = c[2] - MAGIC;
		if (c[0] == g_proc && c[1] == g_sysreq && number < (ucell)ENTRY_COUNT && !CHANGED[number] && ENTRIES[number].addr == addr)
			return ENTRIES[number].fn(stk);
	}
	return interpret(addr, stk);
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
		if (!ENTRIES[i].fn || CHANGED[i] || RESUMES[i] == 2 || HELD[i] || ENTRIES[i].end + room * 2 > entry_end(i)) continue;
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
static bool g_copy;      // the script that runs is a copy, see Switched
static bool g_interrupt; // the thread that runs compiled code can be stopped anywhere, see Switched

// After a pause everything about the running functions is on the script's stack. So the innermost one goes on behind its
// pause, then the one that called it behind that call, and so on, until one has to continue in the interpreter.
static const PointDef *point(ucell at) {
	int low = 0, high = POINT_COUNT;
	while (low < high) { const int mid = (low + high) / 2; if (POINTS[mid].at < at) low = mid + 1; else high = mid; }
	const int i = entry_at(at);
	return low < POINT_COUNT && POINTS[low].at == at && !CHANGED[i] && (PURE[i] || !(g_copy || (g_interrupt && this_thread() != g_thread))) ? &POINTS[low] : nullptr;
}
static NativeDef *natives_of(AMX *amx) { return (NativeDef *)(amx->base + ((const cell *)amx->base)[9]); }
// A native paused that nobody said does that.
static void suggest(AMX *amx, bool failed) {
	static bool done;
	const ucell at = (ucell)amx->cip;
	const int entry = entry_at(at);
	if (done || IMG.sysreq_n || g_copy || this_thread() != g_thread || CHANGED[entry] || point(at)) return;
	const char *name = nullptr;
	if (!script_image || RESUMES[entry] == 2) { // else its Pawn code isn't there
		const ucell operand = *(const ucell *)(g_code + at - 4);
		const cell *h = (const cell *)(amx->base + 36); // natives libraries
		const NativeDef *natives = natives_of(amx);
		for (int i = 0; i < (h[1] - h[0]) / 8 && !name; i++)
			if (operand == (ucell)i || operand == (ucell)natives[i].fn) name = (const char *)amx->base + natives[i].name;
		if (!name) return;
	}
	done = true;
	if (failed) logprintf("[pawn2native] " SCRIPT_NAME ": compile with --pauses %s, so that it can pause", name ? name : "and the name of the native that pauses");
	else logprintf("[pawn2native] " SCRIPT_NAME ": the native '%s' pauses the script, and the code after it runs as Pawn. Compile with --pauses %s to run that as C++ too", name, name);
}
static Regs run_pawn(ucell stk) { return interpret(g_pawn, stk); }

static int callback(AMX *amx, cell index, cell *result, const cell *params) {
	if ((ucell)index < MAGIC) {
		const int err = g_previous(amx, index, result, params);
		if (__builtin_expect(err == SLEEP, 0) && nested((ucell)amx->frm))
			logprintf("[pawn2native] " SCRIPT_NAME ": '%s' paused, but compiled code is waiting for it", ENTRIES[entry_at(amx->cip)].name);
		return err;
	}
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
	if (__builtin_expect(err >= PAUSED, 0)) {
		const char *why = blocked((ucell)amx->cip, (ucell)amx->frm, base);
		if (!why && nested(base)) why = "a function that stays in Pawn";
		if (!why && err == PAUSED) { // the interpreter keeps the registers that we leave in the AMX and returns
			*result = (cell)g_where.pri;
			return SLEEP;
		}
		if (why || !hand_over(err, base)) {
			logprintf("[pawn2native] " SCRIPT_NAME ": '%s' tried to pause, but '%s' can't continue in Pawn", entry.name, why ? why : "it");
			if (err == PAUSED) suggest(amx, true);
			err = amx->error = GENERAL;
			g_where.at = 0;
		} else {
			M(base) = saved; amx->hea = (cell)HEA; amx->stk = (cell)stk;
			amx->frm = frm; amx->cip = cip;
			return 0;
		}
	}
	M(base) = saved; M(stk) = top;
	amx->hea = (cell)HEA; amx->stk = (cell)stk;
	if (err) logprintf("[pawn2native] " SCRIPT_NAME ": '%s' stopped with error %d", entry.name, err);
	if (err && !hand_over(err, base)) return err; // cip still says where
	// amx->error stays as the last native left it, like in the interpreter: if that native raised an error, it also stops
	// the function that called this one through a native such as CallLocalFunction.
	amx->frm = frm; amx->cip = cip;
	return 0;
}

// Compiled code stopped with an error or a pause, started by pawn2native_direct. base is the outermost frame that it knows.
static int stopped(AMX *amx, int err, const char *name, ucell base, cell reset_stk, cell reset_hea) {
	if (err >= PAUSED) {
		const char *why = blocked((ucell)amx->cip, (ucell)amx->frm, base);
		if (!why) {
			if (err == SLEEPS) { // the "sleep" itself is still to come
				amx->cip = (cell)g_where.at; amx->frm = (cell)g_where.frm; amx->stk = (cell)g_where.stk; amx->hea = (cell)HEA;
			}
			else suggest(amx, false);
			amx->pri = (cell)g_where.pri; amx->alt = 0;
			amx->reset_stk = reset_stk; amx->reset_hea = reset_hea;
			return err == SLEEPS ? (int)DIRECT_CONTINUE : (int)SLEEP;
		}
		logprintf("[pawn2native] " SCRIPT_NAME ": '%s' tried to pause, but '%s' can't continue in Pawn", name, why);
		if (err == PAUSED) suggest(amx, true);
		err = amx->error = GENERAL;
		g_where.at = 0;
	}
	logprintf("[pawn2native] " SCRIPT_NAME ": '%s' stopped with error %d", name, err);
	// The interpreter only needs a valid stack to report the error.
	if (reset_hea < amx->hlw || reset_hea + 64 > (cell)base || !fail_again(err, base)) {
		amx->stk = reset_stk; amx->hea = reset_hea;
		return err;
	}
	amx->cip = (cell)g_where.at; amx->frm = (cell)g_where.frm; amx->pri = (cell)g_where.pri; amx->alt = 0;
	amx->stk = (cell)base; amx->hea = reset_hea;
	amx->reset_stk = reset_stk; amx->reset_hea = reset_hea;
	return DIRECT_CONTINUE;
}
static int finished(AMX *amx, int *result, cell pri, cell alt, cell frm, cell stk, cell hea) { // returned to the "halt 0" at the start
	amx->stk = stk; amx->hea = hea;
	amx->frm = frm; amx->cip = 8; amx->pri = pri; amx->alt = alt;
	if (result) *result = pri;
	return 0;
}

// Between thread_detach and thread_attach, PawnPlus continues the script on a thread of its own. It never runs a script on two
// threads at once: the main thread waits until the other one is done, or waits for a native itself. So the variables here can
// be shared, but the natives have to go through the callback that PawnPlus gives the script there. With sync_interrupt it can
// also stop the thread anywhere to run something else in between, see Switched.
static AmxCallback g_main_callback;   // g_previous and the natives of the main thread
static NativeDef *g_main_natives;
static AmxCallback g_thread_callback; // from PawnPlus
static unsigned long g_compiled_on;   // the thread that may run compiled code
static cell g_paused_at;              // where it paused last
static volatile unsigned long g_busy; // the thread that is running compiled code
static inline void barrier() { __asm__ volatile("" ::: "memory"); }
// When PawnPlus stops the thread, it only keeps the heap and stack up to where the AMX says they are, which is where they were
// in the last native. Callbacks overwrite the rest. So in between, the AMX says that much more is in use.
static void cover(AMX *amx, ucell stk) {
	const ucell middle = (HEA + (stk - HEA) / 2) & ~3u, most = 65536;
	if ((cell)(stk - HEA) < 1024) return;
	amx->hea = (cell)(middle - HEA > most ? HEA + most : middle);
	amx->stk = (cell)(stk - middle > most ? stk - most : middle + 128); // amx_Push needs some room
}
static int on_thread(AMX *amx, cell index, cell *result, const cell *params) {
	const ucell stk = (ucell)amx->stk;
	// The main thread can run this script in the meantime.
	g_previous = g_main_callback; NATIVE_TABLE = g_main_natives;
	amx->callback = g_thread_callback;
	const int err = amx->callback(amx, index, result, params);
	g_thread_callback = amx->callback;
	amx->callback = callback;
	g_previous = on_thread; NATIVE_TABLE = THREAD_TABLE;
	if (g_interrupt && !err) cover(amx, stk);
	return err;
}
static cell thread_native(AMX *amx, const cell *params) { // compiled code calls a native
	const ucell operand = *(const ucell *)(g_code + amx->cip - (IMG.sysreq_n ? 8 : 4));
	int index = (int)operand;
	if (operand >= (ucell)THREAD_NATIVES) // the server put the native's address there
		for (index = 0; index < THREAD_NATIVES - 1 && (ucell)g_main_natives[index].fn != operand; index++) {}
	cell result = 0;
	amx->error = on_thread(amx, index, &result, params);
	return result;
}
struct OnThread {
	AMX *amx;
	const unsigned long outer;
	explicit OnThread(AMX *amx) : amx(amx), outer(g_busy) {
		if (!outer) {
			g_busy = this_thread(); // from here on, FrozenThread puts everything back
			barrier();
			for (int i = 0; i < THREAD_NATIVES; i++) THREAD_TABLE[i].fn = NATIVE_TABLE[i].fn ? thread_native : nullptr;
		}
		g_thread_callback = amx->callback;
		amx->callback = callback;
		g_previous = on_thread; NATIVE_TABLE = THREAD_TABLE;
	}
	~OnThread() {
		amx->callback = g_thread_callback;
		g_previous = g_main_callback; NATIVE_TABLE = g_main_natives;
		barrier();
		g_busy = outer;
	}
};
// Runs the script while compiled code is in the middle of something else, and puts everything here back after that:
// - The main thread runs it while the other one is stopped by sync_interrupt. PawnPlus keeps what is in the AMX.
// - "amx_fork" with fork_machine continues in a copy of the script, with its own memory. That has no redirects or stubs, so
//   only functions that never call one in Pawn can run on it.
// - A native that was called in such a copy calls the script itself.
static AMX *g_script; // the script itself
struct Switched {
	const unsigned long busy;
	const ucell hea, heap, alt, base;
	void **const abort;
	const int error;
	const Where where;
	const AmxCallback previous, thread_callback;
	NativeDef *const natives;
	AMX *const shell;
	unsigned char *const data, *const code;
	void *const debug;
	ucell *const patched;
	const bool copy;
	ucell frame[3], original[2];
	explicit Switched(AMX *amx) : busy(g_busy ? wait() : 0), hea(HEA), heap(g_heap), alt(g_alt), base(g_base), abort(g_abort), error(g_error),
		where(g_where), previous(g_previous), thread_callback(g_thread_callback), natives(NATIVE_TABLE), shell(SHELL), data(D), code(g_code),
		debug(g_debug), patched(g_patched), copy(g_copy) {
		for (int i = 0; i < 3; i++) frame[i] = g_frame[i];
		for (int i = 0; i < 2; i++) original[i] = g_original[i];
		g_previous = g_main_callback; g_abort = nullptr;
		if (amx != shell) {
			const cell *h = (const cell *)amx->base;
			g_copy = amx != g_script;
			SHELL = amx; D = amx->data ? amx->data : amx->base + h[4]; g_code = amx->base + h[3];
			if (g_copy) g_debug = amx->debug;
			g_patched = nullptr;
		}
		NATIVE_TABLE = natives_of(amx);
		g_busy = 0;
	}
	~Switched() {
		HEA = hea; g_heap = heap; g_alt = alt; g_base = base; g_abort = abort; g_error = error; g_where = where;
		g_previous = previous; g_thread_callback = thread_callback; NATIVE_TABLE = natives;
		if (SHELL != shell) {
			SHELL = shell; D = data; g_code = code; g_debug = debug; g_patched = patched; g_copy = copy;
			for (int i = 0; i < 2; i++) g_original[i] = original[i];
		}
		for (int i = 0; i < 3; i++) g_frame[i] = frame[i];
		barrier();
		g_busy = busy;
	}
	static unsigned long wait() { // on Linux PawnPlus sends a signal, and doesn't wait until the thread has stopped
		for (int i = 0; i < 2000; i++) __builtin_ia32_pause();
		return g_busy;
	}
};
static bool is_copy(AMX *amx) {
	const cell *a = (const cell *)amx->base, *b = (const cell *)g_script->base; // size, magic.., flags.., code data heap stack start publics natives
	if (!a || a == b || (amx->debug && amx->debug != g_debug) || a[0] != b[0] || a[3] != b[3] || a[4] != b[4] || a[5] != b[5] || a[6] != b[6] || a[8] != b[8] || a[9] != b[9]) return false;
	return !memcmp((const char *)a + 12, (const char *)b + 12, b[9] - 12); // up to the natives: the names and addresses of the publics
}
static bool thread_allowed(AMX *amx, int index) {
	const unsigned long id = this_thread();
	if (!THREAD_NATIVES || (g_busy && g_busy != id)) return false;
	if (index >= 0) return g_compiled_on == id; // called by a native there
	const bool same = g_compiled_on == id && g_paused_at == amx->cip;
	if (!same) g_interrupt = false;
	const PointDef *p = point((ucell)amx->cip);
	if (p && p->detach) {
		g_interrupt = M((ucell)amx->stk + 4) & 2; // sync_interrupt
		p = point((ucell)amx->cip);
	}
	const bool yes = p && (p->detach || same);
	if (yes) g_compiled_on = id;
	else if (g_compiled_on == id) g_compiled_on = 0;
	return yes;
}

struct Resumed { ucell at, frm, stk, pri, alt, base; };
static Regs go_on(ucell where) {
	Resumed &r = *(Resumed *)where;
	while (const PointDef *p = point(r.at)) {
		r.base = r.frm;
		const Regs regs = p->fn(r.at, r.frm, r.stk, r.pri, r.alt);
		r.pri = regs.pri; r.alt = regs.alt;
		r.at = M(r.base + 4); r.stk = r.base + 12 + M(r.base + 8); r.frm = M(r.base); // "retn"
	}
	return { r.pri, r.alt };
}
// The interpreter continues in the Pawn code of these functions, so nothing may be changed there from now on.
static void hold(ucell at, ucell frm) {
	while (at && at < IMG.code_size) {
		HELD[entry_at(at)] = true;
		if (frm < HEA || frm + 8 > IMG.stack_top) break;
		const ucell next = M(frm);
		at = M(frm + 4);
		if (next <= frm) break;
		frm = next;
	}
}
static int resume(AMX *amx, int *result) {
	const cell reset_stk = amx->reset_stk, reset_hea = amx->reset_hea;
	Resumed r = { (ucell)amx->cip, (ucell)amx->frm, (ucell)amx->stk, (ucell)amx->pri, (ucell)amx->alt, (ucell)amx->frm };
	const int start = entry_at(r.at);
	restore_error();
	if (!point(r.at) || amx->debug != g_debug || amx->stk > amx->stp || amx->hea < amx->hlw || amx->hea + 64 > amx->stk) {
		HEA = (ucell)amx->hea;
		hold(r.at, r.frm);
		return DIRECT_NO;
	}
	HEA = (ucell)amx->hea;
	if (g_busy && g_interrupt) cover(amx, r.stk); // not for the main thread, see Switched
	cell value = 0;
	const int err = enter(go_on, (ucell)&r, &value);
	if (__builtin_expect(err, 0)) return stopped(amx, err, ENTRIES[start].name, r.base, reset_stk, reset_hea);
	if (!r.at) return finished(amx, result, (cell)r.pri, (cell)r.alt, (cell)r.frm, reset_stk, reset_hea);
	amx->cip = (cell)r.at; amx->frm = (cell)r.frm; amx->stk = (cell)r.stk; amx->hea = (cell)HEA;
	amx->pri = (cell)r.pri; amx->alt = (cell)r.alt;
	amx->reset_stk = reset_stk; amx->reset_hea = reset_hea;
	hold(r.at, r.frm);
	return DIRECT_CONTINUE;
}

// What amx_Exec and callback() do for a compiled callback, but without the interpreter, see direct.h. Which function belongs to
// the callback is read from the script itself, in case a library changed its table or its code. The AMX ends up like after
// amx_Exec: PawnPlus and others read it.
static inline __attribute__((always_inline)) int start(AMX *amx, int *result, int index, bool on_thread) {
	const cell *h = (const cell *)(amx->base + 32); // publics natives
	const unsigned char *entry = amx->base + h[0] + index * *(short *)(amx->base + 10);
	if (entry >= amx->base + h[1]) return DIRECT_NO;
	const ucell addr = *(const ucell *)entry;
	if (addr > IMG.code_size - 12) return DIRECT_NO;
	const ucell *c = (const ucell *)(g_code + addr);
	if (c[0] != g_proc) return DIRECT_NO;
	int number = (int)(c[2] - MAGIC);
	PublicFn fn;
	if (__builtin_expect(c[1] == g_sysreq && (ucell)number < (ucell)ENTRY_COUNT, 1)) fn = ENTRIES[number].fn;
	else if (CHANGED[number = entry_at(addr)] || !(fn = UNMARKED[number])) return DIRECT_NO;
	const PublicDef &f = ENTRIES[number];
	const cell stk = amx->stk, hea = amx->hea, bytes = amx->paramcount * 4;
	if (on_thread && g_interrupt && !PURE[number]) return DIRECT_NO;
	if (!fn || f.addr != addr || stk > amx->stp || hea < amx->hlw || hea + 128 > stk) return DIRECT_NO; // it reports that
	restore_error();
	HEA = (ucell)hea;
	amx->paramcount = 0;
	const ucell base = (ucell)stk - 12;
	M(base + 8) = (ucell)bytes; M(base + 4) = 0; M(base) = 0; // arguments, return address, the caller's frame
	if (on_thread && g_interrupt) cover(amx, base);
	cell value = 0;
	const int err = enter(fn, base + 4, &value);
	if (__builtin_expect(err, 0)) return stopped(amx, err, f.name, base, stk + bytes, hea);
	return finished(amx, result, value, 0, 0, stk + bytes, hea);
}
// The rare cases of pawn2native_direct. Not in there, because that would make every callback slower.
static __attribute__((noinline)) int switched(AMX *amx, int *result, int index, ServerExec exec) {
	Switched other(amx);
	int answer = DIRECT_NO;
	if (amx != g_script || amx->callback == callback) answer = index < 0 ? resume(amx, result) : start(amx, result, index, false);
	return answer >= 0 ? answer : exec(amx, result, answer == DIRECT_CONTINUE ? -2 : index);
}
static __attribute__((noinline)) int in_thread(AMX *amx, int *result, int index) {
	if (!thread_allowed(amx, index)) return DIRECT_NO;
	OnThread thread(amx);
	const int answer = index < 0 ? resume(amx, result) : start(amx, result, index, true);
	if (index < 0) g_paused_at = amx->cip;
	return answer;
}
extern "C" EXPORT int pawn2native_direct(void *script, int *result, int index, ServerExec exec) {
	AMX *amx = (AMX *)script;
	const bool other = amx != SHELL;
	if (__builtin_expect(other, 0)) { // another script, a copy of this one, or this one while a copy runs
		if (!SHELL || this_thread() != g_thread || (amx != g_script && (index != -2 || !is_copy(amx) || !PURE[entry_at(amx->cip)]))) return DIRECT_NO;
	}
	g_hooked = true;
	if (g_starting || (amx->flags & 0xD000) != 0x9000 || index == -1) return DIRECT_NO; // relocated, natives registered, not "browse"
	if (index < 0 && ENTRIES[entry_at(amx->cip)].addr == (ucell)amx->cip) return DIRECT_NO; // a Pawn function called by compiled code, see interpret()
	if (__builtin_expect(this_thread() != g_thread, 0)) return in_thread(amx, result, index);
	if (__builtin_expect(other || g_busy, 0)) return switched(amx, result, index, exec);
	if (amx->callback != callback) return DIRECT_NO;
	return index < 0 ? resume(amx, result) : start(amx, result, index, false); // AMX_EXEC_CONT is -2
}

extern "C" EXPORT int pawn2native_expects_loader() { return LOADER_VERSION; }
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
	NATIVE_TABLE = g_main_natives = natives_of(amx);
	g_script = amx;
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
	g_debug = SHELL->debug;
	if (g_before) for (int i = 0; i < ENTRY_COUNT; i++) if (CHANGED[i] == 1) to_pawn(i);
}
static void take_over() {
	AMX *amx = SHELL;
	unsigned char *code = g_code;
	// amx_Init may have rewritten opcodes to handler addresses, so copy them from existing code
	ucell proc = *(ucell *)(code + IMG.proc_at);
	ucell sysreq_c = *(ucell *)(code + IMG.sysreq_at), retn = *(ucell *)(code + IMG.retn_at);
	g_proc = proc; g_sysreq = sysreq_c;
	g_debug = amx->debug; g_thread = this_thread();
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
	g_previous = g_main_callback = amx->callback;
	amx->callback = callback;
	logprintf("[pawn2native] " SCRIPT_NAME ": compiled code active: %d functions (%d callbacks), %d left in Pawn", done, callbacks, left);
}
