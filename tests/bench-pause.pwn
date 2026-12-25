// Speed of a loop in a function that has paused, and what a pause costs. Needs PawnPlus. Prints nanoseconds per round, like bench.pwn.
#include <open.mp>
#include <PawnPlus>
#pragma warning disable 217

new gList[50], gSink;

// 10,000 rounds, each a remainder, an array cell, an xor and an add. Inside the function itself, so it is the code after the pause.
#define LOOP for (new i; i < 10000; i++) x += gList[i % 50] ^ i;
// 4,000 rounds at a time, because on a thread GetTickCount first waits for the server's next tick.
#define RUN(%0) { new best = cellmax; for (new t; t < 3; t++) { new n, s = GetTickCount(), e; do { for (new k; k < 4000; k++) LOOP n += 4000; e = GetTickCount() - s; } while (e < 150); new ns = floatround(float(e) * 1000000.0 / float(n)); if (ns < best) best = ns; } printf("BENCH %s %d", %0, best); }

forward BeforePause();
public BeforePause()
{
	new x;
	RUN("BeforePause")
	wait_ticks(1);
	gSink += x;
	SetTimer("AfterPause", 1, false);
}
forward AfterPause();
public AfterPause()
{
	new x;
	wait_ticks(1);
	RUN("AfterPause")
	gSink += x;
	SetTimer("OnThread", 1, false);
}
forward OnThread();
public OnThread()
{
	new x;
	thread_detach(sync_auto);
	RUN("OnThread")
	thread_attach();
	gSink += x;
	SetTimer("InFork", 1, false);
}
forward InFork();
public InFork()
{
	new x;
	if (amx_fork(fork_data))
	{
		RUN("InFork")
		gSink += x;
		amx_fork_end();
	}
	SetTimer("Finish", 1, false);
}
forward Finish();
public Finish() printf("BENCH done %d", gSink != 0);

main() {}
public OnGameModeInit()
{
	for (new i; i < sizeof gList; i++) gList[i] = i * 5;
	SetTimer("BeforePause", 100, false);
	return 1;
}
