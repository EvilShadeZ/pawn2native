// What scripts written for the crashdetect plugin use: OnRuntimeError, and the functions that its crashdetect.inc declares.
#include <open.mp>

native PrintBacktrace();
native PrintNativeBacktrace();
native GetBacktrace(string[], size = sizeof(string));
native GetNativeBacktrace(string[], size = sizeof(string));
native PrintAmxBacktrace(); // the names from before 4.21
native GetAmxBacktrace(string[], size = sizeof(string));
forward OnRuntimeError(code, &bool:suppress);

// The plugin's own interpreter answers these two, the server's leaves pri as it is.
Flags()
{
	#emit ZERO.pri
	#emit LCTRL 255
	#emit RETN
	return 0;
}
LongCallTime()
{
	#emit ZERO.pri
	#emit LCTRL 254
	#emit RETN
	return 0;
}
SetLongCallTime(us)
{
	#emit LOAD.S.pri us
	#emit SCTRL 254
	return us;
}

new gNumbers[10], gZero, gDepth, gSuppress;

Read(i) return gNumbers[i];
Divide(a, b) return a / b;
Show(const what[])
{
	new text[1024];
	new const got = GetBacktrace(text);
	printf("%s: GetBacktrace returned %d, length %d", what, got, strlen(text));
	print(text);
}
Inner(value, const name[], Float:part) { Show("Inner"); PrintBacktrace(); return value + name[0] + floatround(part); }
Outer(value) return Inner(value + 1, "Bob", 1.5) + 1;

// Stays in Pawn because of the caller's address it reads, but is called from compiled code.
InPawn(value)
{
	new where;
	#emit LOAD.S.pri 4
	#emit STOR.S.pri where
	if (where) Show("InPawn");
	return value;
}
CallsPawn(value) { new const got = InPawn(value); return got + 1; }

forward FromNative(n);
public FromNative(n) { Show("FromNative"); return n; }

public OnRuntimeError(code, &bool:suppress)
{
	printf("OnRuntimeError %d, suppress %d", code, suppress);
	Show("OnRuntimeError");
	if (gSuppress) suppress = true;
	if (gDepth) { gDepth = 0; print("an error in OnRuntimeError"); Read(77); print("not reached"); }
	return 1;
}

forward Plain(); public Plain() { print("Plain"); Read(50); print("not reached"); }
forward Hidden(); public Hidden() { print("Hidden"); gSuppress = 1; Read(51); print("not reached"); }
forward Division(); public Division() { print("Division"); gSuppress = 0; Divide(7, gZero); print("not reached"); }
forward Recursion(); public Recursion() { print("Recursion"); Forever(1); print("not reached"); }
Forever(n) return Forever(n + 1) + 1;
forward Nested(); public Nested() { print("Nested"); CallLocalFunction("Plain", ""); print("Nested goes on"); }
forward Again(); public Again() { print("Again"); gDepth = 1; Read(52); print("not reached"); }
forward Backtraces();
public Backtraces()
{
	Outer(4);
	CallsPawn(8);
	CallLocalFunction("FromNative", "i", 3);
	new small[20];
	printf("small: %d", GetBacktrace(small));
	printf("small is \"%s\", %d letters", small, strlen(small));
	new native_[2048];
	printf("GetNativeBacktrace: %d", GetNativeBacktrace(native_));
	printf("has text: %d", strlen(native_) > 30);
	print("before PrintNativeBacktrace");
	PrintNativeBacktrace();
	print("after PrintNativeBacktrace");
	new old[256];
	PrintAmxBacktrace();
	GetAmxBacktrace(old);
	printf("old names: %d", strlen(old) > 5);
}
forward Info();
public Info()
{
	printf("flags %d, long call time %d", Flags(), LongCallTime());
	SetLongCallTime(20000);
	print("Info goes on");
}
forward Done(); public Done() print("DROPIN done");

main() {}

public OnGameModeInit()
{
	static const callbacks[][] = { "Info", "Backtraces", "Plain", "Hidden", "Division", "Recursion", "Nested", "Again", "Plain", "Done" };
	for (new i; i < sizeof callbacks; i++) SetTimer(callbacks[i], 100 + i * 60, false);
	return 1;
}
