// Crashes the server inside a native (crash-plugin.cpp). crashdetect should show the same Pawn functions as without pawn2native.
#include <open.mp>

native CrashNow(const text[], &value);

forward Direct(n, const text[]);
forward Outer(n);
forward ThroughPawn(n);
forward ByTimer(n);

Deep(n, Float:f, const text[])
{
	new local[4];
	local[n % 4] = n;
	CrashNow(text, local[1]);
	return local[0] + floatround(f);
}
Middle(n, const text[]) return Deep(n * 2, 1.5, text) + 1;

public Direct(n, const text[]) { print("crash start"); return Middle(n, text) + 1; }
// a callback inside a native inside a callback
public Outer(n)
{
	new before = n + 1;
	CallLocalFunction("Direct", "is", before, "nested");
	return before;
}
// Stays in Pawn because of the caller's address it reads.
InPawn(n)
{
	new address;
	#emit LOAD.S.pri 4
	#emit STOR.S.pri address
	return address ? Middle(n, "from Pawn") : 0;
}
public ThroughPawn(n) { print("crash start"); return InPawn(n) + 1; }
// other natives ran before it, one of them called back into the script
public ByTimer(n)
{
	new text[32];
	format(text, sizeof text, "timer %d", CallLocalFunction("Harmless", "i", n));
	print("crash start");
	return Middle(strlen(text), text);
}
forward Harmless(n);
public Harmless(n) { return n * 2; }

main() {}

public OnGameModeInit()
{
	new line[8], File:f = fopen("case.txt", io_read);
	fread(f, line);
	fclose(f);
	switch (strval(line))
	{
		case 1: Direct(1, "direct");
		case 2: SetTimerEx("Outer", 100, false, "i", 2);
		case 3: SetTimerEx("ThroughPawn", 100, false, "i", 3);
		case 4: SetTimerEx("ByTimer", 100, false, "i", 4);
	}
	return 1;
}
