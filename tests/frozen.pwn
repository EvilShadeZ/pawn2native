// Callbacks that take far too long, and at the end one that never ends. The reports are checked by reports.py.
#include <open.mp>

new gStop, gSum;

Busy(ms, const name[]) // calls natives all the time
{
	new const start = GetTickCount();
	while (GetTickCount() - start < ms) gSum += name[0];
}
forward Long(ms); public Long(ms) { Busy(ms, "Bob"); }
forward Outer(); public Outer() { CallLocalFunction("Long", "i", 1300); }
forward Fine(); public Fine() { Busy(150, "short"); } // often, but the server goes on in between

Stuck(step) // calls nothing
{
	new count;
	while (!gStop)
	{
		count += step;
		gSum = count;
	}
	return count;
}
forward Endless(); public Endless() { print("Endless"); Stuck(3); print("not reached"); }

main() {}
public OnGameModeInit()
{
	Busy(1300, "start"); // before the server's first round
	SetTimer("Outer", 100, false);
	for (new i; i < 5; i++) SetTimer("Fine", 2000 + i * 200, false);
	SetTimer("Endless", 3500, false);
	return 1;
}
