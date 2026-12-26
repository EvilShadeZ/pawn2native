// Standalone host for the proof of concept: memory block, a few natives, public lookup.
#include "runtime.h"
#include <chrono>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

unsigned char *D;
ucell HEA;
AMX SHELL;
static jmp_buf *g_abort;
Regs interpret(ucell, ucell) { halt(1003); }
Regs call_address(ucell addr, ucell stk) {
	for (int i = 0; i < ENTRY_COUNT; i++) if (ENTRIES[i].addr == addr && ENTRIES[i].fn) return ENTRIES[i].fn(stk);
	halt(1003);
}
ucell flags() { return 0; }
void halt(int code) { longjmp(*g_abort, code ? code : -1); }
void fail(int code, ucell, ucell) { halt(code); }
void bad_index(ucell, ucell, ucell) { halt(4); }
void sleep_at(ucell, ucell, ucell, ucell) { halt(12); }

static std::unordered_map<std::string, PublicFn> g_publics;

// Equivalent of amx_Exec: args are already pushed, bytes = their size.
static int run(PublicFn fn, ucell stk, ucell bytes, cell *ret) {
	jmp_buf env, *outer = g_abort;
	ucell hea = HEA;
	stk -= 4; M(stk) = bytes;
	stk -= 4; M(stk) = 0; M(stk - 4) = 0;
	g_abort = &env;
	int err = setjmp(env);
	if (!err) { Regs r = fn(stk); if (ret) *ret = (cell)r.pri; }
	else HEA = hea;
	g_abort = outer;
	return err;
}

static std::string str(const cell *p) {
	std::string s;
	if ((ucell)*p > 0xFFFFFF) // packed string
		for (int i = 0;; i++) { char c = (char)((ucell)p[i / 4] >> (24 - 8 * (i % 4))); if (!c) return s; s += c; }
	while (*p) s += (char)*p++;
	return s;
}
#define ADDR(v) ((const cell *)(amx->data + (ucell)(v)))

static cell n_print(AMX *amx, const cell *p) { puts(str(ADDR(p[1])).c_str()); return 1; }
static cell n_printf(AMX *amx, const cell *p) {
	std::string f = str(ADDR(p[1])), out;
	int arg = 2;
	for (size_t i = 0; i < f.size(); i++) {
		if (f[i] != '%') { out += f[i]; continue; }
		std::string spec = "%";
		while (++i < f.size() && strchr("0123456789.-", f[i])) spec += f[i];
		if (i >= f.size()) break;
		if (f[i] == '%') { out += '%'; continue; }
		const cell *v = ADDR(p[arg++]);
		char buf[64];
		switch (f[i]) {
			case 's': out += str(v); continue;
			case 'f': { // open.mp cuts extra digits off instead of rounding
				size_t dot = spec.find('.');
				int prec = dot == std::string::npos ? 6 : atoi(spec.c_str() + dot + 1);
				snprintf(buf, sizeof buf, "%.20f", c2f((ucell)*v));
				if (char *d = strchr(buf, '.')) d[prec ? prec + 1 : 0] = 0;
				break;
			}
			case 'x': snprintf(buf, sizeof buf, (spec + "X").c_str(), (unsigned)*v); break;
			case 'c': snprintf(buf, sizeof buf, "%c", (char)*v); break;
			default: snprintf(buf, sizeof buf, (spec + "d").c_str(), (int)*v);
		}
		out += buf;
	}
	puts(out.c_str());
	return 1;
}
static cell n_tick(AMX *, const cell *) {
	using namespace std::chrono;
	return (cell)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
static cell n_numargs(AMX *amx, const cell *) { return *ADDR(amx->frm + 8) / 4; }
static cell n_getarg(AMX *amx, const cell *p) { return ADDR(*ADDR(amx->frm + 12 + p[1] * 4))[p[2]]; }
static cell n_float(AMX *, const cell *p) { return (cell)f2c((float)p[1]); }
static cell n_fadd(AMX *, const cell *p) { return (cell)f2c(c2f(p[1]) + c2f(p[2])); }
static cell n_fmul(AMX *, const cell *p) { return (cell)f2c(c2f(p[1]) * c2f(p[2])); }
static cell n_fdiv(AMX *, const cell *p) { return (cell)f2c(c2f(p[1]) / c2f(p[2])); }
static cell n_calllocal(AMX *amx, const cell *p) {
	auto it = g_publics.find(str(ADDR(p[1])));
	if (it == g_publics.end()) return 0;
	std::string spec = str(ADDR(p[2]));
	ucell stk = (ucell)amx->stk, hea = HEA;
	for (int i = (int)spec.size() - 1; i >= 0; i--) {
		cell v = p[3 + i];
		if (spec[i] == 's') { // copy the string to the heap, pass its address
			const cell *s = ADDR(v);
			v = (cell)HEA;
			do { M(HEA) = (ucell)*s; HEA += 4; } while (*s++);
		} else v = *ADDR(v);
		stk -= 4; M(stk) = (ucell)v;
	}
	cell ret = 0;
	run(it->second, stk, (ucell)spec.size() * 4, &ret);
	HEA = hea; amx->hea = (cell)hea;
	return ret;
}

static const NativeDef HOST[] = {
	{"print", n_print}, {"printf", n_printf}, {"GetTickCount", n_tick}, {"numargs", n_numargs},
	{"getarg", n_getarg}, {"float", n_float}, {"floatadd", n_fadd}, {"floatmul", n_fmul},
	{"floatdiv", n_fdiv}, {"CallLocalFunction", n_calllocal},
};

int main() {
	for (NativeDef *n = NATIVES; n->name; n++) {
		for (const NativeDef &h : HOST) if (!strcmp(h.name, n->name)) n->fn = h.fn;
		if (!n->fn) { fprintf(stderr, "missing native %s\n", n->name); return 1; }
	}
	for (const PublicDef *p = PUBLICS; p->name; p++) g_publics[p->name] = p->fn;
	D = (unsigned char *)calloc(1, IMG.stack_top + 8);
	memcpy(D, IMG.data, IMG.data_size);
	HEA = IMG.heap_start;
	SHELL.data = D;
	int err = run(MAIN, IMG.stack_top, 0, nullptr);
	if (err) printf("HALT error %d\n", err);
}
