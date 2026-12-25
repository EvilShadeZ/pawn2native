// A profile for reports.py. The functions compare their own time with what it says.
#include <open.mp>

new gCells[100], gText[200], gSink, gTime[4];

Mix(n) { new x = n; for (new i; i < n; i++) x = (x * 31 + i) ^ (x >>> 7); gSink += x; return x; }
MixMore(n) { new x = n; for (new i; i < n * 3; i++) x = (x * 31 + i) ^ (x >>> 7); gSink += x; return x; }
Cells(n) { for (new i; i < n; i++) gCells[i % 100] = gCells[(i + 7) % 100] + i; }
Texts(n) { for (new i; i < n; i++) format(gText, sizeof gText, "%s has %d points and %.2f health", "Player", i, 99.5); }

forward Work();
public Work()
{
	new const now = GetTickCount();
	while (GetTickCount() == now) {} // start with a whole millisecond
	new const from = GetTickCount();
	while (GetTickCount() - from < 4) Mix(500);
	new const second = GetTickCount();
	while (GetTickCount() - second < 8) MixMore(500);
	new const third = GetTickCount();
	while (GetTickCount() - third < 4) Cells(500);
	new const fourth = GetTickCount();
	while (GetTickCount() - fourth < 8) Texts(20);
	new const end = GetTickCount();
	gTime[0] += second - from; gTime[1] += third - second; gTime[2] += fourth - third; gTime[3] += end - fourth;
}
forward Inner(n);
public Inner(n) return MixMore(n);
forward Outer();
public Outer() for (new i; i < 20; i++) CallLocalFunction("Inner", "i", 2000);

forward Times();
public Times() { printf("PROFILE Mix %d MixMore %d Cells %d Texts %d", gTime[0], gTime[1], gTime[2], gTime[3]); }
forward Done();
public Done() print("PROFILE done");

main() {}

public OnGameModeInit()
{
	SetTimer("Work", 50, true);
	SetTimer("Outer", 40, true);
	SetTimer("Times", 5000, false);
	SetTimer("Done", 5500, false);
	SendRconCommand("profile 5");
	return 1;
}
