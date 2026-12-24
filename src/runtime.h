// Shared by the generated C++ and host.cpp.
#pragma once
#ifndef PLUGIN
#include <cstring>
#endif
#define memcpy __builtin_memcpy
#define memmove __builtin_memmove
#define memcmp __builtin_memcmp
typedef int cell;
typedef unsigned ucell;
struct Regs { ucell pri, alt; };
typedef Regs (*PublicFn)(ucell stk);

#ifdef PLUGIN
struct AMX; // the server's own struct (32-bit layout from amx.h)
typedef int (*AmxCallback)(AMX *, cell, cell *, const cell *);
struct __attribute__((packed)) AMX {
	unsigned char *base, *data;
	AmxCallback callback;
	void *debug;
	cell cip, frm, hea, hlw, stk, stp;
	int flags;
	int usertags[4];
	void *userdata[4];
	int error, paramcount;
	cell pri, alt, reset_stk, reset_hea, sysreq_d;
};
typedef cell (*NativeFn)(AMX *amx, const cell *params);
struct NativeDef { NativeFn fn; ucell name; }; // entry in the .amx header, filled in by the server
#else
// Thin stand-in for the AMX struct: just what natives look at.
struct AMX { unsigned char *data; cell hea, stk, frm, pri; };
typedef cell (*NativeFn)(AMX *amx, const cell *params);
struct NativeDef { const char *name; NativeFn fn; };
#endif
struct PublicDef { const char *name; PublicFn fn; ucell addr, named, end; }; // end: where the redirect stops
struct Image { const ucell *data; ucell data_size, heap_start, stack_top, code_size, data_hash, proc_at, sysreq_at, retn_at, sysreq_n, back_at, back_end; };

// Supplied by the generated file.
extern const Image IMG;
#ifndef PLUGIN
extern NativeDef NATIVES[];
#endif
extern const PublicDef PUBLICS[];
extern const PublicFn MAIN;
extern const PublicDef ENTRIES[];
extern const int ENTRY_COUNT;

// Supplied by host.cpp or plugin.cpp.
extern unsigned char *D;
extern ucell HEA;
#ifdef PLUGIN
extern AMX *SHELL;
extern NativeDef *NATIVE_TABLE;
#else
extern AMX SHELL;
#endif
[[noreturn]] void halt(int code);
Regs interpret(ucell addr, ucell stk); // calls a function that stays in Pawn; its arguments and return address are pushed
ucell flags(); // control register 9

// may_alias-free: every access to the block goes through ucell.
#define M(a) (*(ucell *)(D + (ucell)(a)))
#define PUSH(v) do { ucell v_ = (v); stk -= 4; M(stk) = v_; } while (0)
#define POP(r) do { r = M(stk); stk += 4; } while (0)
// Same checks as amx_Exec: stack/heap collision (3) and wild addresses (5).
#define STKCHK() do { if ((cell)HEA + 64 > (cell)stk) halt(3); } while (0)
#define CHK(a) do { if (__builtin_expect(((a) >= HEA && (a) < stk) || (a) >= IMG.stack_top, 0)) halt(5); } while (0)

static inline float c2f(ucell c) { float f; memcpy(&f, &c, 4); return f; }
static inline ucell f2c(float f) { ucell c; memcpy(&c, &f, 4); return c; }
static inline ucell fcmp(float a, float b) { return a == b ? 0u : a > b ? 1u : ~0u; }
static inline ucell loadb(ucell a, ucell n) {
	return n == 1 ? D[a] : n == 2 ? *(unsigned short *)(D + a) : M(a);
}
static inline void storeb(ucell a, ucell v, ucell n) {
	if (n == 1) D[a] = (unsigned char)v; else if (n == 2) *(unsigned short *)(D + a) = (unsigned short)v; else M(a) = v;
}
static inline void sdiv(ucell num, ucell den, ucell &q, ucell &r) { // rounds down, like Pawn
	if (!den) halt(11);
	if (den == ~0u) { q = 0u - num; r = 0; return; }
	cell n = (cell)num, d = (cell)den, a = n / d, b = n % d;
	if (b && (b ^ d) < 0) { a--; b += d; }
	q = (ucell)a; r = (ucell)b;
}
static inline void udiv(ucell num, ucell den, ucell &q, ucell &r) {
	if (!den) halt(11);
	q = num / den; r = num % den;
}
static inline void range(ucell a, ucell n) { if (a > IMG.stack_top || n > IMG.stack_top - a) halt(5); }
static inline void movs(ucell to, ucell from, ucell n) { range(to, n); range(from, n); memmove(D + to, D + from, n); }
static inline ucell cmps(ucell a, ucell b, ucell n) { range(a, n); range(b, n); return (ucell)memcmp(D + a, D + b, n); }
static inline void fill(ucell a, ucell v, ucell n) { range(a, n); for (; n >= 4; n -= 4, a += 4) M(a) = v; }
// Like amx_Exec, keep our own heap pointer: PawnPlus can leave a meaningless one in the AMX struct.
static inline ucell sysreq(int idx, ucell stk, ucell frm) {
	const ucell hea = HEA;
#ifdef PLUGIN
	AMX *amx = SHELL;
	amx->hea = (cell)HEA; amx->stk = (cell)stk; amx->frm = (cell)frm; amx->error = 0;
	NativeFn fn = NATIVE_TABLE[idx].fn;
	if (!fn) halt(19); // native not found
	ucell r = (ucell)fn(amx, (const cell *)(D + stk));
	HEA = hea;
	if (amx->error) halt(amx->error);
#else
	SHELL.hea = (cell)HEA; SHELL.stk = (cell)stk; SHELL.frm = (cell)frm;
	ucell r = (ucell)NATIVES[idx].fn(&SHELL, (const cell *)(D + stk));
	HEA = hea;
#endif
	return r;
}
