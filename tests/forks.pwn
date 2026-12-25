// amx_fork at each level, amx_commit, amx_fork_end and thread_fix in PawnPlus: with compiled functions, natives, callbacks,
// awaits and script errors inside a fork. Compared between Pawn and compiled by run-legacy.sh.
#include <open.mp>
#include <PawnPlus>
#pragma warning disable 217

new gList[50], gGlobal, gDone, gZero;
Sum(n, &out) { new x; for (new i; i < n; i++) x += gList[i % 50] ^ i; out = x; return x + n; }
Deep(n) { new out; if (n) return Deep(n - 1) + Sum(100 * n, out) + out; return 1; }
Pawn(n) // jumps to a calculated address, so it stays in Pawn
{
	new out;
	#emit lctrl 6
	#emit add.c 28
	#emit sctrl 6
	#emit nop
	#emit nop
	#emit nop
	Sum(n, out);
	return out + strlen("four");
}
where() {
	#emit lctrl 4
	#emit retn
	return 0;
}
forward Called(n);
public Called(n) { gGlobal += n; return Deep(n); }
forward Waits(n);
public Waits(n) { new a = n; gGlobal++; wait_ticks(1); a += Deep(n); printf("Waits %d %d", a, gGlobal > 0); gDone++; return a; }

forward Fork(level, use_data, n);
public Fork(level, use_data, n)
{
	new a = n, text[32] = "before", result = -1, amx_err:error, s = where();
	gGlobal = n;
	if (amx_fork(fork_level:level, result, bool:use_data, error))
	{
		a += Deep(n); gGlobal += 100; text = "inside";
		printf("in %d %d: %d %d '%s' %d %d", level, use_data, a, gGlobal, text, CallLocalFunction("Called", "i", 3), gGlobal);
		return a * 10;
	}
	printf("after %d %d: %d %d '%s' %d %d %d", level, use_data, a, gGlobal, text, result, _:error, s == where());
	gDone++;
	return a + Deep(2);
}
Inner(level, n) // the fork ends in the middle, with callers on the stack
{
	new a = n, result = -1, amx_err:error;
	if (amx_fork(fork_level:level, result, true, error)) { a += Deep(3); gGlobal = a; printf("Inner in %d", a); if (n & 1) amx_fork_end(); a++; }
	else printf("Inner out %d %d %d", a, result, _:error);
	return a + Deep(1);
}
forward Middle(level, n);
public Middle(level, n)
{
	new x = Deep(n), r = Inner(level, n) * 3;
	printf("Middle %d %d: %d %d %d", level, n, x, r, gGlobal);
	gDone++;
	return r + x;
}
forward Commit(level, context);
public Commit(level, context)
{
	new a = 5, result = -1, amx_err:error;
	if (amx_fork(fork_level:level, result, true, error))
	{
		a = Deep(3); gGlobal = 77;
		amx_commit(bool:context);
		printf("committed %d %d %d", a, gGlobal, Deep(2));
	}
	else printf("not committed %d", a);
	printf("Commit %d %d: %d %d", level, context, a, gGlobal);
	gDone++;
	return a;
}
forward Fails(level, kind);
public Fails(level, kind)
{
	new a[4], result = -1, amx_err:error;
	a[1] = Deep(kind);
	if (amx_fork(fork_level:level, result, true, error))
	{
		a[1]++;
		if (kind == 0) printf("not reached %d", 5 / gZero);
		if (kind == 1) printf("not reached %d", a[gZero + 4]);
		if (kind == 2) return Pawn(a[1] & 63);
		if (kind == 3) { wait_ticks(1); printf("fork waited %d", Deep(2)); gDone++; return 1; }
	}
	printf("Fails %d %d: %d %d %d", level, kind, a[1], _:error ? 0 : result, _:error); // no result after an error
	gDone++;
	return a[1];
}
forward Many(level);
public Many(level) // forks in a loop, and in each other
{
	new total, result;
	for (new i; i < 20; i++) { if (amx_fork(fork_level:level, result, true)) { new r; if (i % 5 == 0 && amx_fork(fork_level:level, r, true)) return Deep(1); return Deep(i % 4) + r + i; } total = total * 7 + result; }
	if (amx_fork(fork_level:level, result, true)) { gGlobal = 3; amx_fork_end(); }
	printf("Many %d: %d", level, total);
	gDone++;
	return total;
}
forward Fixed(n);
public Fixed(n) // called on a thread, the rest runs on the main thread
{
	new id[24], other[24], a = n * 2, x = Deep(n);
	thread_id(id);
	new bool:fixed = thread_fix();
	thread_id(other);
	for (new i; i < 5; i++) a += Deep(i);
	printf("Fixed %d %d: %d, other thread %d", n, fixed, a + x, strcmp(id, other) != 0);
	return a;
}
forward Threads(n);
public Threads(n)
{
	new r = CallLocalFunction("Fixed", "i", n);
	thread_detach(sync_interrupt);
	r += CallLocalFunction("Fixed", "i", n + 1);
	r += Deep(3);
	thread_attach();
	printf("Threads %d: %d", n, r);
	gDone++;
	return r;
}

forward Start();
public Start()
{
	for (new i; i < 50; i++) gList[i] = i * i;
	for (new level; level < 3; level++)
	{
		for (new n; n < 2; n++) printf("Fork: %d", CallLocalFunction("Fork", "iii", level, n, 4 + n));
		for (new n; n < 3; n++) printf("Middle: %d", CallLocalFunction("Middle", "ii", level, n));
		for (new n; n < 2; n++) printf("Commit: %d", CallLocalFunction("Commit", "ii", level, n));
		for (new n; n < 4; n++) printf("Fails: %d", CallLocalFunction("Fails", "ii", level, n));
		printf("Many: %d", CallLocalFunction("Many", "i", level));
	}
	CallLocalFunction("Waits", "i", 3);
	printf("Start %d", where() > 0);
	SetTimerEx("Threads", 200, false, "i", 2);
	SetTimer("Finish", 700, false);
}
forward Finish();
public Finish() { printf("done %d", gDone); print("forks end"); }
main() { print("forks start"); SetTimer("Start", 200, false); }
