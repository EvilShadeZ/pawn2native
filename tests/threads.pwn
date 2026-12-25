// Code between thread_detach and thread_attach in PawnPlus, in each sync mode: compiled functions that it calls, directly,
// through each other and after a function that detached. Compared between Pawn and compiled by run-legacy.sh.
#include <open.mp>
#include <PawnPlus>
#pragma warning disable 217

new gList[50], gDone, gTicks;
Sum(n, &out) { new x; for (new i; i < n; i++) x += gList[i % 50] ^ i; out = x; return x + n; }
Deep(n) { new out; if (n) return Deep(n - 1) + Sum(100 * n, out) + out; return 1; }
Text(dest[], const from[], size = sizeof dest) { new i; for (; i < size - 1 && from[i]; i++) dest[i] = from[i] + 1; dest[i] = 0; return i; }
Heap(n) { new out; return Sum(n, out) + Sum(n + 1, out) + out; }
Leave(sync_flags:mode) { thread_detach(mode); return Deep(2); }
Shape(n) <> { return n; }
Shape(n) <shape:round> { new out; return Sum(n * 3, out); }
Shape(n) <shape:square> { return Deep(n); }

forward Work(mode, n);
public Work(mode, n)
{
	new text[20], out, x = Deep(n);
	thread_detach(sync_flags:mode);
	x += Deep(n);
	for (new i; i < 300; i++) x = x * 31 + Sum(2000, out) + out;
	x += Text(text, "HAL 9000") + Heap(n) + Shape(n);
	thread_attach();
	printf("Work %d %d: %d '%s' %d", mode, n, x, text, Deep(n));
	gDone++;
	return x;
}
forward Left(mode);
public Left(mode)
{
	new x = Leave(sync_flags:mode);
	x += Heap(x & 255);
	thread_attach();
	printf("Left %d: %d", mode, x + Heap(3));
	gDone++;
	return x;
}
// natives, thread_sync, a function that stays in Pawn, and one that attaches itself
Pawn(n) // jumps to a calculated address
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
Back(n) { new text[32]; format(text, sizeof text, "back %d", n); thread_attach(); print(text); return Deep(n) + strlen(text); }
forward Natives(mode, n);
public Natives(mode, n)
{
	new text[40], id[24], main_id[24], sum;
	thread_id(main_id);
	thread_detach(sync_flags:mode);
	thread_id(id);
	for (new i; i < 5; i++)
	{
		format(text, sizeof text, "%s%d,", text, Deep(i));
		sum += strlen(text) + max(i, n) + Pawn(i + 60) + strval("12");
		if (i & 1) thread_sync();
	}
	sum += Heap(n) + strcmp(id, main_id) * 0;
	new r = Back(n);
	thread_detach(sync_flags:mode); // again
	sum += Deep(n) + Pawn(n);
	thread_attach();
	wait_ticks(1);
	printf("Natives %d %d: %d %d '%s' %d", mode, n, sum, r, text, Deep(n));
	gDone++;
	return sum;
}
forward Tick();
public Tick() { new out; if (Sum(20, out)) gTicks++; } // on the main thread in between
forward Start();
public Start()
{
	static step;
	if (gDone < step) return 1; // one at a time, for the same order of lines
	for (new i; i < 50; i++) gList[i] = i * i;
	if (step & 1) state shape:round; else state shape:square;
	switch (step++)
	{
		case 0, 1: printf("start %d", CallLocalFunction("Work", "ii", sync_explicit, step));
		case 2, 3: printf("start %d", CallLocalFunction("Work", "ii", sync_auto, step));
		case 4, 5: printf("start %d", CallLocalFunction("Work", "ii", sync_interrupt, step));
		case 6: printf("start %d", CallLocalFunction("Left", "i", sync_explicit));
		case 7: printf("start %d", CallLocalFunction("Left", "i", sync_auto));
		case 8: printf("start %d", CallLocalFunction("Left", "i", sync_interrupt));
		case 9, 10: printf("start %d", CallLocalFunction("Natives", "ii", sync_explicit, step));
		case 11, 12: printf("start %d", CallLocalFunction("Natives", "ii", sync_auto, step));
		case 13: printf("start %d", CallLocalFunction("Natives", "ii", sync_interrupt, step));
		case 14: { printf("done %d %d", gDone, gTicks > 10); print("threads end"); }
	}
	return 1;
}
main() { print("threads start"); SetTimer("Tick", 5, true); SetTimer("Start", 50, true); }
