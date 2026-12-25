// Slow callbacks for reports.py. With a limit of 20 ms, only the ones named Slow... may be reported.
#include <open.mp>

Wait(ms) { for (new start = GetTickCount(); GetTickCount() - start < ms;) {} }

forward Quick();
public Quick() { Wait(2); }
forward SlowAlone();
public SlowAlone() { Wait(40); }
forward SlowInner(n);
public SlowInner(n) { Wait(n); }
forward SlowOuter();
public SlowOuter()
{
	CallLocalFunction("Quick", "");
	CallLocalFunction("SlowInner", "i", 40);
	CallLocalFunction("Quick", "");
}
forward SlowSum(); // no single callback in it is to blame
public SlowSum() { for (new i; i < 20; i++) CallLocalFunction("Quick", ""); }
forward SlowOften();
public SlowOften() { Wait(30); }
forward Done();
public Done() { print("SLOW done"); }

main() {}

public OnGameModeInit()
{
	SetTimer("Quick", 100, false);
	SetTimer("SlowAlone", 200, false);
	SetTimer("SlowOuter", 300, false);
	SetTimer("SlowSum", 400, false);
	SetTimer("SlowOften", 500, true);
	SetTimer("Done", 11500, false);
	return 1;
}
