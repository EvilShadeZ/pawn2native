// A script error inside a callback that another function called with CallLocalFunction. When a native raised the error, Pawn
// stops the calling functions too. After its own errors, such as a bad index, the caller goes on.
#include <open.mp>

new gNumbers[10];
new gLow = 3, gZero;

// Stays in Pawn because of the caller's address it reads.
InPawn(const name[], i)
{
	new address;
	#emit LOAD.S.pri 4
	#emit STOR.S.pri address
	return address ? CallLocalFunction(name, "i", i) : 0;
}
BadClampInPawn(i)
{
	new address;
	#emit LOAD.S.pri 4
	#emit STOR.S.pri address
	return address ? clamp(i, gLow, gZero) : 0;
}
Helper(i) { new r = clamp(i, gLow, gZero); return r + 1; }

forward Fine(i);
public Fine(i) { return i * 2; }
forward Quiet(i); // calls no native at all
public Quiet(i) { return gNumbers[i]; }
forward Native(i);
public Native(i) { print(" Native"); Helper(i); print(" not reached"); return 1; }
forward NativeInPawn(i);
public NativeInPawn(i) { print(" NativeInPawn"); BadClampInPawn(i); print(" not reached"); return 1; }
forward Index(i);
public Index(i) { print(" Index"); gNumbers[i] = 1; print(" not reached"); return 1; }
forward Divide(i);
public Divide(i) { print(" Divide"); printf(" not reached %d", i / gZero); return 1; }

forward Local(const name[]);
public Local(const name[])
{
	printf("Local %s", name);
	new r = CallLocalFunction(name, "i", 50);
	printf("Local goes on %d", r);
	return 1;
}
forward Remote(const name[]);
public Remote(const name[])
{
	printf("Remote %s", name);
	new r = CallRemoteFunction(name, "i", 50);
	printf("Remote goes on %d", r);
	return 1;
}
forward ThroughPawn(const name[]);
public ThroughPawn(const name[])
{
	printf("ThroughPawn %s", name);
	new r = InPawn(name, 50);
	printf("ThroughPawn goes on %d", r);
	return 1;
}
forward Two(const name[]);
public Two(const name[])
{
	printf("Two %s", name);
	new r = CallLocalFunction("Local", "s", name);
	printf("Two goes on %d", r);
	return 1;
}
// The error is over after this one, and an old error must not stop anything later.
forward After(i);
public After(i)
{
	new r = CallLocalFunction("Fine", "i", 4) + CallLocalFunction("Quiet", "i", 4);
	printf("After: %d", r);
	r = CallLocalFunction("Index", "i", 50);
	printf("After goes on %d", r);
	return 1;
}
forward QuietIndex(i);
public QuietIndex(i) { gNumbers[i]++; return 1; }
forward Done();
public Done() { print("nested end"); }

main() {}

public OnGameModeInit()
{
	print("nested start");
	new const callers[][] = { "Local", "Remote", "ThroughPawn", "Two" }, errors[][] = { "Native", "NativeInPawn", "Index", "Divide", "Fine" };
	new time = 50;
	for (new c; c < sizeof callers; c++) for (new e; e < sizeof errors; e++)
	{
		SetTimerEx(callers[c], time += 40, false, "s", errors[e]);
		SetTimerEx("QuietIndex", time += 40, false, "i", 60); // an error without any native in between
		SetTimerEx("After", time += 40, false, "i", 0);
	}
	SetTimer("Done", time + 100, false);
	return 1;
}
