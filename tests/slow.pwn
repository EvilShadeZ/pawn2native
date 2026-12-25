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
forward SlowNatives(); // the script itself does next to nothing
public SlowNatives() { new text[128]; for (new start = GetTickCount(); GetTickCount() - start < 40;) format(text, sizeof text, "%s %d %.2f", "text", start, 1.5); }
forward SlowError(); // slow, and then it fails: both are reported
public SlowError() { new list[3], i = GetTickCount() ? 3 : 0; Wait(40); list[i] = 1; print("not reached"); }
forward Almost(); // just under the limit, unless the computer was busy
public Almost()
{
	new const start = GetTickCount();
	Wait(16);
	if (GetTickCount() - start > 18) print("Almost took too long");
}
forward SlowOften();
public SlowOften() { Wait(30); }
forward Done();
public Done() { print("SLOW done"); }

main() {}

public OnGameModeInit()
{
	SetTimer("Quick", 100, false);
	SetTimer("SlowAlone", 200, false);
	SetTimer("SlowNatives", 250, false);
	SetTimer("SlowOuter", 300, false);
	SetTimer("SlowError", 350, false);
	SetTimer("SlowSum", 400, false);
	SetTimer("Almost", 450, false);
	SetTimer("SlowOften", 500, true);
	SetTimer("Done", 11500, false);
	return 1;
}
