// Changes its own code while it starts, like libraries that hook functions, in ways that the build knows nothing about.
#include <open.mp>

new gCalls;

First(n) return n + 1;
Second(n) { gCalls++; return n + 1000; }
Third(n) return n * 7;
Fourth(n) { gCalls += 2; return n + 5000; }
Outer(n) { new r = First(n); return r * 2; }
Deeper(n) return n > 2 ? Deeper(n - 1) : Outer(n) + 1;
CallsThird(n) return Third(n) + 1;
Late(n) return First(n) + 3;
Untouched(n)
{
	new sum, list[5];
	for (new i = 0; i < 5; i++) list[i] = i * n;
	for (new i = 0; i < 5; i++) sum += list[i];
	return sum;
}

forward Quiet(n);
public Quiet(n) return Untouched(n) + 1;
forward ByName(n);
public ByName(n) return Deeper(n) + Untouched(n);
forward Install();
forward Again();
forward Finish();

ReadCode(at)
{
	new address, value;
	#emit lctrl 1
	#emit stor.s.pri address
	#emit lctrl 0
	#emit load.s.alt address
	#emit sub
	#emit load.s.alt at
	#emit add
	#emit stor.s.pri address
	#emit lref.s.pri address
	#emit stor.s.pri value
	return value;
}
WriteCode(at, value)
{
	new address;
	#emit lctrl 1
	#emit stor.s.pri address
	#emit lctrl 0
	#emit load.s.alt address
	#emit sub
	#emit load.s.alt at
	#emit add
	#emit stor.s.pri address
	#emit load.s.pri value
	#emit sref.s.pri address
	return at;
}
KnownFirst() return First(1);
KnownSecond() return Second(1);
// Addresses in memory differ from those in the file. This is by how much: the same in both of these calls.
Base()
{
	static base;
	if (base) return base;
	new a, b, first, second;
	#emit const.pri KnownFirst
	#emit stor.s.pri a
	#emit const.pri KnownSecond
	#emit stor.s.pri b
	#emit const.pri First
	#emit stor.s.pri first
	#emit const.pri Second
	#emit stor.s.pri second
	for (new at = 4; at < 60; at += 4)
	{
		base = ReadCode(a + at) - first;
		if (base && base == ReadCode(b + at) - second) return base;
	}
	return base = 0;
}

// Points the "call" in one function at another function. The amount of code to look at is small, these functions are.
Redirect(inside, from, to)
{
	for (new at = inside + 4; at < inside + 200; at += 4)
		if (ReadCode(at) == from + Base()) return WriteCode(at, to + Base()) != 0;
	return 0;
}
// Replaces the start of a function with a jump to another one, over the place where compiled code is connected.
Replace(function, by, jump)
{
	WriteCode(function, jump);
	WriteCode(function + 4, by + Base());
	return 1;
}

show(const when[])
{
	printf("%s: outer %d, deeper %d, by name %d, third %d %d, late %d, untouched %d %d, calls %d", when, Outer(1), Deeper(5),
		CallLocalFunction("ByName", "i", 4), Third(2), CallsThird(3), Late(1), Untouched(3), CallLocalFunction("Quiet", "i", 2), gCalls);
}

public Install()
{
	new outer, first, second, third, fourth, jump;
	#emit const.pri Outer
	#emit stor.s.pri outer
	#emit const.pri First
	#emit stor.s.pri first
	#emit const.pri Second
	#emit stor.s.pri second
	#emit const.pri Third
	#emit stor.s.pri third
	#emit const.pri Fourth
	#emit stor.s.pri fourth
	jump = JumpInstruction();
	printf("redirected %d", Redirect(outer, first, second));
	if (jump) printf("replaced %d", Replace(third, fourth, jump));
}
// Finds a jump back to the start of a loop. Opcodes in memory can differ from those in the file.
JumpInstruction()
{
	new address;
	#emit const.pri Loop
	#emit stor.s.pri address
	new target = address + Base();
	for (new at = address; at < address + 200; at += 4)
		if (ReadCode(at + 4) > target && ReadCode(at + 4) < at + Base()) return ReadCode(at);
	return 0;
}
Loop()
{
	new n;
	while (n < 3) n++;
	return n;
}

public Again()
{
	new late, first, second;
	#emit const.pri Late
	#emit stor.s.pri late
	#emit const.pri First
	#emit stor.s.pri first
	#emit const.pri Second
	#emit stor.s.pri second
	printf("redirected later %d", Redirect(late, first, second));
	SetTimer("Finish", 100, false);
}

public Finish()
{
	show("later");
	print("changes end");
}

main()
{
	show("main");
	SetTimer("Again", 100, false);
}

public OnGameModeInit()
{
	print("changes start");
	gCalls = Loop() + KnownFirst() + KnownSecond() - 1006;
	CallLocalFunction("Install", "");
	return 1;
}
