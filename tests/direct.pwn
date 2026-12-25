// Callbacks after the start of the server, when "direct_callbacks" starts compiled ones without the interpreter: pauses, errors,
// forks, threads and other uses of PawnPlus that depend on how a callback leaves the script behind. Needs PawnPlus.
#include <open.mp>
#include <PawnPlus>

new gNumbers[10], gDone, gZero;

stock where()
{
	new here;
	#emit LCTRL 4
	#emit STOR.S.pri here
	return here;
}
stock heapAt()
{
	new here;
	#emit LCTRL 2
	#emit STOR.S.pri here
	return here;
}
Fill(a[], n, by) { for (new i; i < n; i++) a[i] = i * by; return n; }
Sum(const a[], n) { new s; for (new i; i < n; i++) s = s * 7 + a[i]; return s; }
Read(i) return gNumbers[i];
Forever(n) { new a[20]; a[n % 20] = n; return Forever(n + 1) + a[3]; }

forward Plain(a, Float:b, const text[]);
public Plain(a, Float:b, const text[]) { printf("Plain %d %.2f '%s' args %d", a, b, text, numargs()); return a * 2; }
forward ByRef(&a, text[], size);
public ByRef(&a, text[], size) { a++; format(text, size, "changed %d", a); return a; }
forward Nothing();
public Nothing() {}
forward Ticks(n);
public Ticks(n)
{
	new a[8];
	Fill(a, 8, n);
	printf("Ticks %d stack %d heap %d", n, where(), heapAt());
	wait_ticks(1);
	printf("Ticks again %d sum %d stack %d heap %d", n, Sum(a, 8), where(), heapAt());
	wait_ms(20);
	printf("Ticks end %d sum %d", n, Sum(a, 8));
	gDone++;
	return n + 1;
}
forward Result(n);
public Result(n) { task_yield(n * 3); wait_ticks(2); printf("Result goes on %d", n); gDone++; return n + 1; }
forward Bad(i);
public Bad(i) { print("Bad"); printf("not reached %d", Read(i)); return 1; }
forward BadLater(i);
public BadLater(i) { wait_ticks(1); print("BadLater"); printf("not reached %d", Read(i)); return 1; }
forward Divide(i);
public Divide(i) { print("Divide"); printf("not reached %d", i / gZero); return 1; }
forward Endless();
public Endless() { print("Endless"); return Forever(0); }
forward BadNative(i);
public BadNative(i) { print("BadNative"); printf("not reached %d", clamp(i, 3, gZero)); return 1; }
forward Asleep(n);
public Asleep(n) { new a[4]; Fill(a, 4, n); print("Asleep"); sleep 5; printf("Asleep goes on %d", Sum(a, 4)); return n; }
forward Fork(n);
public Fork(n)
{
	new a = n, result;
	if (amx_fork(fork_machine, result)) { a++; printf("in the fork %d", a); return a * 10; }
	printf("after the fork %d result %d", a, result);
	if (amx_fork(fork_data, result)) { a++; printf("in the second %d", a); amx_commit(); printf("committed %d", a); }
	printf("Fork end %d", a);
	gDone++;
	return a;
}
forward Thread(n);
public Thread(n)
{
	new s;
	thread_detach(sync_auto);
	for (new i; i < 20000; i++) s = s * 31 + i;
	thread_attach();
	printf("Thread %d %d", n, s);
	gDone++;
	return s;
}
forward Parallel(n);
public Parallel(n)
{
	new s;
	amx_parallel_begin(50);
	for (new i; i < 200; i++) s += i;
	amx_parallel_end();
	printf("Parallel %d %d", n, s);
	gDone++;
	return s;
}
forward Before(n);
public Before(n) { printf("Before %d", n); return 0; } // 0: the callback itself runs too
forward Nested(n);
public Nested(n)
{
	new r = CallLocalFunction("Ticks", "i", n);
	printf("Nested: %d stack %d heap %d", r, where(), heapAt());
	r = CallLocalFunction("Bad", "i", 40);
	printf("Nested: %d stack %d heap %d", r, where(), heapAt());
	if (n) r = CallLocalFunction("Nested", "i", n - 1);
	return r + n;
}
forward Finish();
public Finish() { printf("done %d", gDone); print("direct end"); }

forward Start();
public Start()
{
	new text[32] = "text", n = 5;
	printf("Plain: %d", CallLocalFunction("Plain", "ifs", 4, 2.5, "some text"));
	printf("ByRef: %d", CallLocalFunction("ByRef", "dsd", n, text, sizeof text));
	printf("Nothing: %d", CallLocalFunction("Nothing", ""));
	printf("Remote: %d", CallRemoteFunction("Plain", "ifs", 7, 0.5, ""));
	printf("Ticks: %d", CallLocalFunction("Ticks", "i", 3));
	printf("Result: %d", CallLocalFunction("Result", "i", 3));
	printf("Bad: %d", CallLocalFunction("Bad", "i", 10));
	printf("Bad: %d", CallLocalFunction("Bad", "i", -1));
	printf("BadLater: %d", CallLocalFunction("BadLater", "i", 11));
	printf("Divide: %d", CallLocalFunction("Divide", "i", 7));
	printf("Endless: %d", CallLocalFunction("Endless", ""));
	printf("Asleep: %d", CallLocalFunction("Asleep", "i", 6));
	printf("Nested: %d", CallLocalFunction("Nested", "i", 2));
	printf("Fork: %d", CallLocalFunction("Fork", "i", 1));
	printf("Parallel: %d", CallLocalFunction("Parallel", "i", 1));
	pawn_register_callback("Ticks", "Before");
	printf("Ticks: %d", CallLocalFunction("Ticks", "i", 8));
	new Task:t = task_new();
	task_keep(t, true);
	printf("bound %d", task_bind(t, "Result", "i", 9));
	SetTimerEx("Thread", 300, false, "i", 1);
	SetTimerEx("BadNative", 500, false, "i", 1);
	SetTimer("Finish", 900, false);
	printf("Start end, stack %d heap %d", where(), heapAt());
}
main() { print("direct start"); SetTimer("Start", 200, false); }
