// Script errors, each a few functions deep. With crashdetect, a compiled script should report the same as Pawn.
#include <open.mp>

new gNumbers[10];
new gZero;

Read(const list[], i) return list[i];
ReadGlobal(i) return gNumbers[i];
WriteGlobal(i, value) { gNumbers[i] = value; return 1; }
Middle(i)
{
	new before = i * 2;
	return before + ReadGlobal(i);
}
Divide(a, b)
{
	return a / b;
}
Deep(n)
{
	new space[256];
	space[n % 256] = n;
	return Deep(n + 1) + space[0];
}
// Stays in Pawn because of the caller's address it reads, but is called from compiled code.
InPawn(i)
{
	new address;
	#emit LOAD.S.pri 4
	#emit STOR.S.pri address
	return address ? ReadGlobal(i) : 0;
}
CallsPawn(i) { new r = InPawn(i); return r + 1; }

forward Bounds(i);
public Bounds(i) { print("Bounds"); Middle(i); print("not reached"); }
forward Negative(i);
public Negative(i) { print("Negative"); WriteGlobal(i, 5); print("not reached"); }
forward Address(i);
public Address(i) { print("Address"); printf("not reached %d", Read(gNumbers, i)); }
forward Division(i);
public Division(i) { print("Division"); Divide(i, gZero); print("not reached"); }
forward Recursion(i);
public Recursion(i) { print("Recursion"); Deep(i); print("not reached"); }
forward Mixed(i);
public Mixed(i) { print("Mixed"); CallsPawn(i); print("not reached"); }
forward Nested(i);
public Nested(i)
{
	print("Nested");
	CallLocalFunction("Bounds", "i", i);
	print("Nested goes on");
	Divide(i, gZero);
	print("not reached");
}
forward Done();
public Done() { print("ERRORS done 1"); }

main() {}

public OnGameModeInit()
{
	SetTimerEx("Bounds", 100, false, "i", 50);
	SetTimerEx("Negative", 200, false, "i", -3);
	SetTimerEx("Address", 300, false, "i", 100000000);
	SetTimerEx("Division", 400, false, "i", 7);
	SetTimerEx("Recursion", 500, false, "i", 1);
	SetTimerEx("Mixed", 600, false, "i", 60);
	SetTimerEx("Nested", 700, false, "i", 70);
	SetTimer("Done", 900, false);
	return 1;
}
