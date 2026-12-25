// Functions that pause: compiled until the first pause, the rest runs as Pawn. Needs PawnPlus.
#include <open.mp>
#include <PawnPlus>

forward Waits(n);
forward Counts(n);
forward Nested(n);
forward Fails(n);
forward Many(id, n);
forward Waker(Task:t, value);
forward Outer(n);
forward Finish();

new gDone, Task:gTask;

// an address in the stack, to see that it is exactly the same after a pause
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
sum(const a[], n)
{
	new s;
	for (new i = 0; i < n; i++) s = s * 7 + a[i];
	return s;
}
bare()
{
	wait_ticks(1);
	return 5;
}
fill(a[], n, by)
{
	for (new i = 0; i < n; i++) a[i] = i * by;
	return n;
}
// loops back to its very first instruction
countdown(n)
{
	while (n > 0)
	{
		wait_ticks(1);
		printf("countdown %d", n);
		n--;
	}
	return n;
}
deep(level, &out, const name[])
{
	new a[8], Float:f = float(level) * 1.5;
	fill(a, 8, level + 1);
	if (level == 0)
	{
		printf("deepest '%s' stack %d heap %d", name, where(), heapAt());
		wait_ms(20);
		printf("deepest after '%s' stack %d heap %d", name, where(), heapAt());
		out = sum(a, 8);
		return 1;
	}
	new r = deep(level - 1, out, name) + level;
	printf("level %d r %d sum %d f %.2f out %d '%s' stack %d", level, r, sum(a, 8), f, out, name, where());
	wait_ticks(level);
	printf("level %d again %d", level, sum(a, 8));
	return r * 2;
}
public Waits(n)
{
	printf("waits %d stack %d heap %d", n, where(), heapAt());
	new out, r = deep(4, out, "a literal") + bare() + deep(1, out, "another");
	printf("waits result %d out %d stack %d heap %d", r, out, where(), heapAt());
	gDone++;
	return r + n;
}
public Counts(n)
{
	printf("countdown gave %d", countdown(n));
	gDone++;
	return n;
}
public Nested(n)
{
	task_yield(n * 3);
	printf("nested %d", n);
	wait_ms(10);
	printf("nested after %d", n);
	gDone++;
	return n + 1;
}
public Fails(n)
{
	new a[4];
	wait_ticks(2);
	printf("fails next %d", n);
	a[n] = 1;
	printf("not reached %d", a[0]);
	return 1;
}
// many of them at the same time, each with its own copy of the stack
public Many(id, n)
{
	new a[16], total;
	fill(a, 16, id);
	for (new i = 0; i < n; i++)
	{
		wait_ticks(1 + (id + i) % 3);
		total += sum(a, 16) + i;
	}
	gDone++;
	if (total != sum(a, 16) * n + n * (n - 1) / 2) printf("many %d wrong", id);
	return total;
}
public Waker(Task:t, value)
{
	task_set_result(t, value);
}
awaits(n)
{
	gTask = task_new();
	SetTimerEx("Waker", 30, false, "ii", _:gTask, n * 11);
	new local = n * 2;
	new got = task_await(gTask);
	printf("awaited %d local %d", got, local);
	return got + local;
}
public Outer(n)
{
	// a pause inside a call from a native: that call returns early, this function goes on
	new r = CallLocalFunction("Nested", "i", n);
	printf("outer: nested gave %d, stack %d heap %d", r, where(), heapAt());
	r = awaits(n);
	printf("outer end %d", r);
	gDone++;
	return r;
}
public Finish()
{
	if (gDone < 5 + 50) return 0;
	printf("done %d", gDone);
	print("pauses end");
	return 1;
}
main()
{
	print("pauses start");
	printf("Waits returned %d", CallLocalFunction("Waits", "i", 7));
	printf("Outer returned %d", CallLocalFunction("Outer", "i", 5));
	printf("Fails returned %d", CallLocalFunction("Fails", "i", 6));
	printf("Counts returned %d", CallLocalFunction("Counts", "i", 3));
	for (new i = 0; i < 50; i++) CallLocalFunction("Many", "ii", i, 5 + i % 4);
	SetTimer("Finish", 1500, true);
	new Task:t = task_new();
	task_keep(t, true);
	printf("bound %d", task_bind(t, "Nested", "i", 9));
}
