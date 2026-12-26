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
struct Image { const ucell *data; ucell data_size, heap_start, stack_top, code_size, data_hash, proc_at, sysreq_at, retn_at, sysreq_n, back_at, back_end, fail_at, fail_end; };

// Supplied by the generated file.
extern const Image IMG;
#ifndef PLUGIN
extern NativeDef NATIVES[];
#endif
extern const PublicDef PUBLICS[];
extern const PublicFn MAIN;
extern const PublicDef ENTRIES[];
extern const int ENTRY_COUNT;
// The script rewrites itself while it starts: take over after that, without the functions it CHANGED (per entry).
extern const bool LATE;
extern unsigned char CHANGED[];
// Which compiled function calls which, as entry numbers. For scripts that are not LATE, see mark_changed in plugin.cpp.
struct CallDef { ucell callee, caller; };
extern const CallDef CALLS[];
extern const int CALL_COUNT;

// Supplied by host.cpp or plugin.cpp.
extern unsigned char *D;
extern ucell HEA;
#ifdef PLUGIN
extern AMX *SHELL;
extern NativeDef *NATIVE_TABLE;
extern NativeDef THREAD_TABLE[];
extern const int THREAD_NATIVES; // 0 if nothing can run on a PawnPlus thread
#else
extern AMX SHELL;
#endif
[[noreturn]] void halt(int code);
// The same, and let the interpreter report the error at this place: the instruction and its function's frame.
// Arguments in registers, so the check costs the calling function nothing.
[[noreturn]] __attribute__((regparm(3))) void fail(int code, ucell at, ucell frm);
[[noreturn]] __attribute__((regparm(3))) void bad_index(ucell at, ucell frm, ucell index);
Regs interpret(ucell addr, ucell stk); // calls a function that stays in Pawn; its arguments and return address are pushed
Regs call_address(ucell addr, ucell stk); // calls the function at this address, compiled or not
ucell flags(); // control register 9
// How a function can continue in Pawn after a pause, per entry: 0 not at all, 1 if its Pawn code is there, 2 it is meant to.
extern const unsigned char RESUMES[];
extern unsigned char HELD[]; // per entry: was on the stack of a paused script, which may still continue there
// The places behind a pause where compiled code can go on, in order: with the registers of the interpreter there.
// detach: that pause is thread_detach.
struct PointDef { ucell at; Regs (*fn)(ucell at, ucell frm, ucell stk, ucell pri, ucell alt); ucell detach; };
extern const PointDef POINTS[];
extern const PublicFn UNMARKED[];  // per entry: compiled, but without a redirect because a PawnPlus thread can call it
extern const unsigned char PURE[]; // per entry: compiled, and so is everything that it calls
extern const int POINT_COUNT;
[[noreturn]] __attribute__((regparm(3))) void native_error(ucell result, ucell at, ucell frm); // or the native paused the script
[[noreturn]] void sleep_at(ucell at, ucell frm, ucell stk, ucell pri); // the "sleep" statement

// may_alias-free: every access to the block goes through ucell.
#define M(a) (*(ucell *)(D + (ucell)(a)))
#define PUSH(v) do { ucell v_ = (v); stk -= 4; M(stk) = v_; } while (0)
#define POP(r) do { r = M(stk); stk += 4; } while (0)
// Same checks as amx_Exec: stack/heap collision (3) and wild addresses (5). "at" is the address of the instruction.
#define STKCHK(at) do { if (__builtin_expect((cell)HEA + 64 > (cell)stk, 0)) fail(3, at, frm); } while (0)
#define STKLOW(at) do { if (__builtin_expect((cell)stk > (cell)IMG.stack_top, 0)) fail(7, at, frm); } while (0)
#define HEAPLOW(at) do { if (__builtin_expect((cell)HEA < (cell)IMG.heap_start, 0)) fail(8, at, frm); } while (0)
#define CHK(a, at) do { if (__builtin_expect(((a) >= HEA && (a) < stk) || (a) >= IMG.stack_top, 0)) fail(5, at, frm); } while (0)
#define BOUNDS(max, at) do { if (__builtin_expect(pri > (max), 0)) bad_index(at, frm, pri); } while (0)

static inline float c2f(ucell c) { float f; memcpy(&f, &c, 4); return f; }
static inline ucell f2c(float f) { ucell c; memcpy(&c, &f, 4); return c; }
// In this order: if both are NaN the result is the first one. C++ may swap them.
static inline float fadd(float a, float b) { __asm__("addss %1,%0" : "+x"(a) : "xm"(b)); return a; }
static inline float fmul(float a, float b) { __asm__("mulss %1,%0" : "+x"(a) : "xm"(b)); return a; }
static inline ucell fcmp(float a, float b) { return a == b ? 0u : a > b ? 1u : ~0u; }
// For FAST_MATHS in amx2cpp.py. The compiler's own instructions, because C++ leaves the result for values that don't fit a cell open.
typedef float Float4 __attribute__((vector_size(16)));
typedef double Double2 __attribute__((vector_size(16)));
static inline ucell fsqroot(ucell c) { return f2c(__builtin_ia32_sqrtss((Float4){c2f(c)})[0]); }
static inline ucell fabsolute(ucell c) { return c2f(c) >= 0 ? c : c ^ 0x80000000u; } // so -0.0 stays, and NaN changes its sign
static inline ucell clamp(ucell v, ucell low, ucell high) { return (cell)v < (cell)low ? low : (cell)v > (cell)high ? high : v; }
static inline ucell fround(ucell c, ucell mode) { // 1 down, 2 up, 3 towards zero, anything else to nearest with halves up
	const double x = mode - 1 < 3 ? (double)c2f(c) : (double)c2f(c) + .5;
	const cell i = __builtin_ia32_cvttsd2si((Double2){x}); // cuts off the fraction
	if (mode == 3 || i == (cell)0x80000000) return (ucell)i; // the second: NaN or too large, always this value
	return (ucell)(mode == 2 ? i + (i < x) : i - (i > x));
}
static inline ucell ffract(ucell c) { // towards zero, so negative numbers stay negative
	const float a = c2f(c);
	const cell whole = __builtin_ia32_cvttss2si((Float4){a});
	return a == 0 ? 0 : f2c(a - (whole == (cell)0x80000000 ? a : (float)whole)); // the second: NaN, infinity or without a fraction
}
// Sine and such come from the same library functions the server uses, called the way its compiler calls them: on Linux it
// takes the result straight from the processor's 80-bit register, and the inverse ones there are the float versions.
extern "C" {
#ifdef _WIN32
// Through the import table: some MinGW versions have no plain "sin" in their library for ucrtbase.
#define LIB1(name) extern double (*const lib_##name)(double) __asm__("__imp__" #name);
LIB1(sin) LIB1(cos) LIB1(tan) LIB1(asin) LIB1(acos) LIB1(atan) LIB1(log) LIB1(log10)
extern double (*const lib_atan2)(double, double) __asm__("__imp__atan2");
extern double (*const lib_pow)(double, double) __asm__("__imp__pow");
#else
#define LIB __attribute__((const))
LIB long double lib_sin(double) __asm__("sin"), lib_cos(double) __asm__("cos"), lib_tan(double) __asm__("tan");
LIB long double lib_asin(float) __asm__("asinf"), lib_acos(float) __asm__("acosf"), lib_atan(float) __asm__("atanf");
LIB long double lib_atan2(float, float) __asm__("atan2f");
LIB long double lib_pow(double, double) __asm__("pow"), lib_log(double) __asm__("log"), lib_log10(double) __asm__("log10");
// The version the server asks for. Newer ones differ (asin(2) has another sign) and don't exist on older systems.
__asm__(".symver sin,sin@GLIBC_2.0\n.symver cos,cos@GLIBC_2.0\n.symver tan,tan@GLIBC_2.0\n.symver asinf,asinf@GLIBC_2.0\n"
	".symver acosf,acosf@GLIBC_2.0\n.symver atanf,atanf@GLIBC_2.0\n.symver atan2f,atan2f@GLIBC_2.0\n"
	".symver pow,pow@GLIBC_2.0\n.symver log,log@GLIBC_2.0\n.symver log10,log10@GLIBC_2.0");
#endif
}
static inline float radians(ucell c, ucell mode) { // 1 degrees, 2 grades, anything else is radians already
	const float a = c2f(c);
	return mode == 1 ? (float)(a * 3.1415926535897932384626433832795 / 180.0) : mode == 2 ? (float)(a * 3.1415926535897932384626433832795 / 200.0) : a;
}
static inline ucell degrees(float a) { return f2c((float)(a * 180.f / 3.14159265358979323846)); }
static inline ucell flog(float a, float base) { // both above 0. The server's compiler stores each logarithm as a double first
	return f2c(base == 10.0f ? (float)(double)lib_log10(a) : (float)((double)lib_log(a) / (double)lib_log(base)));
}
// For FAST_STRINGS in amx2cpp.py: the results of amxstring.c. A string whose first cell is above 0xffffff is packed: four characters
// per cell, the first one in the highest byte. Strings end with a zero. Four cells at a time, as long as that doesn't read past the
// script's memory.
typedef int Int4 __attribute__((vector_size(16)));
typedef char Byte16 __attribute__((vector_size(16)));
typedef Int4 Text4 __attribute__((aligned(1), may_alias));
enum : ucell { NO_ANSWER = 0x80000000 }; // the native has to do it
static inline Int4 text4(ucell a) { return *(const Text4 *)(D + a); }
static inline Int4 all4(ucell c) { return (Int4){(int)c, (int)c, (int)c, (int)c}; }
static inline int which4(Int4 found) { return __builtin_ia32_pmovmskb128((Byte16)found); } // four bits per cell
static inline Int4 same_bytes(Int4 x, Int4 y) { return (Int4)((Byte16)x == (Byte16)y); }
static inline bool is_text(ucell a, ucell stk) { return !(a >= HEA && a < stk) && a < IMG.stack_top; }
static inline bool is_packed(ucell a) { return M(a) > 0xffffff; }
template <bool packed> static inline ucell letter(ucell a, ucell i) { return packed ? D[a + (i ^ 3)] : M(a + i * 4); }
static inline ucell lower(ucell c) { return c - 'A' < 26 ? c + 32 : c; }
static __attribute__((noinline, unused)) ucell text_length(ucell a) {
	ucell at = a;
	if (is_packed(a)) {
		for (; at + 16 <= IMG.stack_top; at += 16)
			if (const int m = which4(same_bytes(text4(at), all4(0)))) { at += (ucell)__builtin_ctz(m) & ~3u; break; }
		ucell n = at - a;
		while (letter<true>(a, n)) n++;
		return n;
	}
	for (; at + 16 <= IMG.stack_top; at += 16)
		if (const int m = which4(text4(at) == all4(0))) return (at - a + __builtin_ctz(m)) / 4;
	while (M(at)) at += 4;
	return (at - a) / 4;
}
#ifdef _WIN32
template <bool packed> static inline bool only_ascii(ucell a) {
	for (ucell i = 0; const ucell c = letter<packed>(a, i); i++) if (c > 127) return false;
	return true;
}
#endif
template <bool pa, bool pb> static __attribute__((noinline, unused)) ucell compare_texts(ucell a, ucell b, ucell nocase, cell most) {
	ucell i = 0;
	if (!nocase && pa == pb)
		for (const cell step = pa ? 16 : 4; most >= step && a + 16 <= IMG.stack_top && b + 16 <= IMG.stack_top; a += 16, b += 16, most -= step) {
			const Int4 x = text4(a), end = pa ? same_bytes(x, all4(0)) : x == all4(0);
			if (which4((x == text4(b)) & ~end) != 0xffff) break;
		}
	for (; most > 0; i++, most--) {
		ucell x = letter<pa>(a, i), y = letter<pb>(b, i);
		if (!x || !y) return x ? 1 : y ? ~0u : 0;
		if (nocase) {
#ifdef _WIN32
			if ((x | y) > 127) return NO_ANSWER; // what is lower case there depends on the computer's language
#endif
			x = lower(x); y = lower(y);
		}
		if (x != y) return (cell)x < (cell)y ? ~0u : 1;
	}
	return 0;
}
static inline ucell text_compare(ucell a, ucell b, ucell nocase, cell most, ucell stk) {
	if (!is_text(a, stk) || !is_text(b, stk)) return NO_ANSWER;
	return is_packed(a) ? is_packed(b) ? compare_texts<true, true>(a, b, nocase, most) : compare_texts<true, false>(a, b, nocase, most)
	                    : is_packed(b) ? compare_texts<false, true>(a, b, nocase, most) : compare_texts<false, false>(a, b, nocase, most);
}
template <bool pt, bool ps> static __attribute__((noinline, unused)) ucell find_text(ucell text, ucell sub, ucell nocase, cell start) {
#ifdef _WIN32
	if (nocase && !(only_ascii<pt>(text) && only_ascii<ps>(sub))) return NO_ANSWER;
#endif
	if (start > 0x3fffffff) return NO_ANSWER; // it counts too far there
	const ucell c0 = letter<ps>(sub, 0);
	if (!c0 || (start > 0 && (ucell)start >= text_length(text))) return ~0u;
	const ucell first = nocase ? lower(c0) : c0, upper = nocase && first - 'a' < 26 ? first - 32 : first;
	if (pt && first > 255) return ~0u;
	const Int4 first4 = all4(pt ? first * 0x01010101 : first), upper4 = all4(pt ? upper * 0x01010101 : upper);
	for (ucell i = start > 0 ? (ucell)start : 0;; i++) {
		if (pt)
			for (ucell at; (at = text + (i & ~3u)) + 16 <= IMG.stack_top; i = (i & ~3u) + 16) {
				const Int4 x = text4(at);
				ucell m = (ucell)which4(same_bytes(x, first4) | same_bytes(x, upper4) | same_bytes(x, all4(0)));
				m = (m & 0x1111) << 3 | (m & 0x2222) << 1 | (m & 0x4444) >> 1 | (m & 0x8888) >> 3; // the first character is in the last byte
				m >>= i & 3;
				if (m) { i += (ucell)__builtin_ctz(m); break; }
			}
		else
			for (ucell at; (at = text + i * 4) + 16 <= IMG.stack_top; i += 4) {
				const Int4 x = text4(at);
				if (const int m = which4((x == first4) | (x == upper4) | (x == all4(0)))) { i += (ucell)__builtin_ctz(m) / 4; break; }
			}
		const ucell c = letter<pt>(text, i);
		if (!c) return ~0u;
		if (c != first && c != upper) continue;
		for (ucell n = 1;; n++) {
			const ucell x = letter<ps>(sub, n);
			if (!x) return i;
			const ucell y = letter<pt>(text, i + n);
			if (x != y && !(nocase && lower(x) == lower(y))) break;
		}
	}
}
static inline ucell text_find(ucell text, ucell sub, ucell nocase, cell start, ucell stk) {
	if (!is_text(text, stk) || !is_text(sub, stk)) return NO_ANSWER;
	return is_packed(text) ? is_packed(sub) ? find_text<true, true>(text, sub, nocase, start) : find_text<true, false>(text, sub, nocase, start)
	                       : is_packed(sub) ? find_text<false, true>(text, sub, nocase, start) : find_text<false, false>(text, sub, nocase, start);
}
static inline ucell loadb(ucell a, ucell n) {
	return n == 1 ? D[a] : n == 2 ? *(unsigned short *)(D + a) : M(a);
}
static inline void storeb(ucell a, ucell v, ucell n) {
	if (n == 1) D[a] = (unsigned char)v; else if (n == 2) *(unsigned short *)(D + a) = (unsigned short)v; else M(a) = v;
}
static inline void sdiv(ucell num, ucell den, ucell &q, ucell &r, ucell at, ucell frm, bool plain) { // rounds down, like Pawn
	if (!den) fail(11, at, frm);
	if (den == ~0u) { q = 0u - num; r = 0; return; }
	// For "sdiv", which only hand-written code uses, the interpreter takes the remainder of the result instead.
	cell n = (cell)num, d = (cell)den, a = n / d, b = plain ? a % d : n % d;
	if (b && (b ^ d) < 0) { a--; b += d; }
	q = (ucell)a; r = (ucell)b;
}
static inline void udiv(ucell num, ucell den, ucell &q, ucell &r, ucell at, ucell frm) {
	if (!den) fail(11, at, frm);
	q = num / den; r = num % den;
}
static inline void range(ucell a, ucell n, ucell stk, ucell at, ucell frm) {
	const ucell end = a + n;
	if (__builtin_expect((a >= HEA && a < stk) || a >= IMG.stack_top || (end > HEA && end < stk) || end > IMG.stack_top, 0)) fail(5, at, frm);
}
static inline void movs(ucell to, ucell from, ucell n, ucell stk, ucell at, ucell frm) { range(to, n, stk, at, frm); range(from, n, stk, at, frm); memmove(D + to, D + from, n); }
static inline ucell cmps(ucell a, ucell b, ucell n, ucell stk, ucell at, ucell frm) { range(a, n, stk, at, frm); range(b, n, stk, at, frm); return (ucell)memcmp(D + a, D + b, n); }
static inline void fill(ucell a, ucell v, ucell n, ucell stk, ucell at, ucell frm) { range(a, n, stk, at, frm); for (; n >= 4; n -= 4, a += 4) M(a) = v; }
// Like amx_Exec, keep our own heap pointer: PawnPlus can leave a meaningless one in the AMX struct.
static inline ucell sysreq(int idx, ucell stk, ucell frm, ucell at, ucell next) {
	const ucell hea = HEA;
#ifdef PLUGIN
	AMX *amx = SHELL;
	amx->hea = (cell)HEA; amx->stk = (cell)stk; amx->frm = (cell)frm; amx->cip = (cell)next; amx->error = 0;
	NativeFn fn = NATIVE_TABLE[idx].fn;
	if (!fn) fail(19, at, frm); // native not found
	ucell r = (ucell)fn(amx, (const cell *)(D + stk));
	HEA = hea;
	if (__builtin_expect(amx->error, 0)) native_error(r, at, frm);
#else
	SHELL.hea = (cell)HEA; SHELL.stk = (cell)stk; SHELL.frm = (cell)frm;
	ucell r = (ucell)NATIVES[idx].fn(&SHELL, (const cell *)(D + stk));
	HEA = hea;
#endif
	return r;
}
