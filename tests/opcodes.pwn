// Every opcode that calculates something, with many values, and the checks and errors of the others.
// The Pawn version runs on the server's own interpreter, so this shows any difference with it.
#include <open.mp>
#pragma warning disable 203, 204, 215, 217, 240, 241

new const VALUES[] = {0, 1, -1, 2, -2, 3, 7, -7, 8, 31, 32, 33, 127, 128, 255, 256, 65535, 0x12345678, cellmax, cellmin, cellmin + 1, -6, 100};
new gHash;

mix(value) { gHash = (gHash ^ value) * 16777619; }

// Runs one instruction with both values in the registers, and keeps what is in them afterwards.
#define RUN(%0) { gHash = 0; for (new i; i < sizeof VALUES; i++) for (new j; j < sizeof VALUES; j++) { new a = VALUES[i], b = VALUES[j]; __emit(load.s.pri a, load.s.alt b, %0, stor.s.pri a, stor.s.alt b); mix(a); mix(b); } printf("%s: %x", #%0, gHash); }
// The same without the values it can't divide.
#define TRY(%0,%1) { gHash = 0; for (new i; i < sizeof VALUES; i++) for (new j; j < sizeof VALUES; j++) { new a = VALUES[i], b = VALUES[j]; if (%1) continue; __emit(load.s.pri a, load.s.alt b, %0, stor.s.pri a, stor.s.alt b); mix(a); mix(b); } printf("%s: %x", #%0, gHash); }

Two()
{
	RUN(add)
	RUN(sub)
	RUN(sub.alt)
	RUN(smul)
	RUN(umul)
	RUN(and)
	RUN(or)
	RUN(xor)
	RUN(shl)
	RUN(shr)
	RUN(sshr)
	RUN(eq)
	RUN(neq)
	RUN(less)
	RUN(leq)
	RUN(grtr)
	RUN(geq)
	RUN(sless)
	RUN(sleq)
	RUN(sgrtr)
	RUN(sgeq)
	RUN(idxaddr)
	RUN(xchg)
	RUN(move.pri)
	RUN(move.alt)
	TRY(sdiv.alt, !a || (a == -1 && b == cellmin))
	TRY(sdiv, !b || (b == -1 && a == cellmin))
	TRY(udiv, !b)
	TRY(udiv.alt, !a)
}
One()
{
	RUN(not)
	RUN(neg)
	RUN(invert)
	RUN(sign.pri)
	RUN(sign.alt)
	RUN(inc.pri)
	RUN(inc.alt)
	RUN(dec.pri)
	RUN(dec.alt)
	RUN(zero.pri)
	RUN(zero.alt)
	RUN(nop)
}
Constant()
{
	RUN(add.c -1)
	RUN(add.c 2147483647)
	RUN(smul.c -3)
	RUN(smul.c 65537)
	RUN(shl.c.pri 0)
	RUN(shl.c.pri 1)
	RUN(shl.c.pri 31)
	RUN(shl.c.alt 3)
	RUN(shr.c.pri 0)
	RUN(shr.c.pri 1)
	RUN(shr.c.pri 31)
	RUN(shr.c.alt 3)
	RUN(idxaddr.b 0)
	RUN(idxaddr.b 1)
	RUN(idxaddr.b 2)
	RUN(align.pri 1)
	RUN(align.pri 2)
	RUN(align.pri 4)
	RUN(align.alt 1)
	RUN(align.alt 2)
	RUN(align.alt 4)
	RUN(eq.c.pri 0)
	RUN(eq.c.pri -1)
	RUN(eq.c.alt 0)
	RUN(eq.c.alt 7)
}
// The conditional jumps, as pawncc writes them.
Jumps()
{
	gHash = 0;
	for (new i; i < sizeof VALUES; i++) for (new j; j < sizeof VALUES; j++)
	{
		new a = VALUES[i], b = VALUES[j], taken;
		if (a == b) taken |= 1;
		if (a != b) taken |= 2;
		if (a < b) taken |= 4;
		if (a <= b) taken |= 8;
		if (a > b) taken |= 16;
		if (a >= b) taken |= 32;
		if (a) taken |= 64;
		if (!b) taken |= 128;
		if (a < b <= 100) taken |= 256;
		mix(taken);
	}
	printf("jumps: %x", gHash);
}

// Too big for the number of bits: the processor only looks at the lowest five.
BigShifts(n)
{
	new a, b, c, d;
	#emit load.s.pri n
	#emit shl.c.pri 33
	#emit stor.s.pri a
	#emit load.s.pri n
	#emit shr.c.pri 32
	#emit stor.s.pri b
	#emit load.s.alt n
	#emit shl.c.alt 40
	#emit stor.s.alt c
	#emit load.s.alt n
	#emit shr.c.alt 36
	#emit stor.s.alt d
	printf("big shifts %x %x %x %x, in Pawn %x %x %x", a, b, c, d, n << 33, n >> 34, n >>> 35);
}

Memory()
{
	new block[4] = {0x11223344, 0x55667788, -1, 5}, other[4], a, b;
	#emit addr.pri block
	#emit lodb.i 1
	#emit stor.s.pri a
	#emit addr.pri block
	#emit lodb.i 2
	#emit stor.s.pri b
	printf("lodb %x %x", a, b);
	#emit addr.alt block
	#emit const.pri 0x1FF
	#emit strb.i 1
	#emit addr.alt block
	#emit add.c 4
	printf("strb %x %x", block[0], block[1]);
	#emit addr.alt other
	#emit addr.pri block
	#emit movs 10
	printf("movs %x %x %x %x", other[0], other[1], other[2], other[3]);
	#emit addr.alt other
	#emit addr.pri block
	#emit cmps 16
	#emit stor.s.pri a
	#emit addr.alt other
	#emit const.pri 9
	#emit fill 11
	printf("cmps %d fill %d %d %d %d", a != 0, other[0], other[1], other[2], other[3]);
	#emit lctrl 3
	#emit stor.s.pri a
	#emit lctrl 1
	#emit stor.s.pri b
	printf("lctrl top %d data %d", a, b);
	#emit push.c 5
	#emit const.pri 6
	#emit swap.pri
	#emit stor.s.pri a
	#emit pop.alt
	#emit stor.s.alt b
	printf("swap %d %d", a, b);
	#emit heap 8
	#emit stor.s.alt a
	#emit heap -8
	#emit stor.s.alt b
	printf("heap %d", b - a);
}

Pick(n)
{
	switch (n)
	{
		case cellmin: return 1;
		case -5: return 2;
		case 0: return 3;
		case 1 .. 3: return 4;
		case 1000000: return 5;
		case cellmax: return 6;
	}
	return 0;
}
// The Linux server doesn't find the last two, the Windows server does.
FarApart(n)
{
	switch (n)
	{
		case -2000000000: return 1;
		case -1900000000: return 2;
		case 1900000000: return 3;
		case 2000000000: return 4;
	}
	return 0;
}

// Hand-written code can hand over a value in a register instead of as an argument.
Register()
{
	new value;
	#emit stor.s.pri value
	return value;
}
CallsRegister()
{
	new r;
	#emit push.c 0
	#emit const.pri 77
	#emit call Register
	#emit stor.s.pri r
	return r;
}
// Takes one more argument than it was given off the stack.
TakesMore()
{
	#emit const.pri 4
	#emit stor.s.pri 8
	return 1;
}
CallsTakesMore()
{
	new before, after;
	#emit lctrl 4
	#emit stor.s.pri before
	#emit push.c 123
	#emit push.c 0
	#emit call TakesMore
	#emit lctrl 4
	#emit stor.s.pri after
	#emit load.s.pri before
	#emit sctrl 4
	return after - before;
}

// Errors: each callback prints its name, and the server or crashdetect prints the error.
#define FAILS(%0) forward %0(); public %0() { new local[4]; print("- " #%0);
#define END ; print("not reached"); return local[0]; }
FAILS(ReadGap) __emit(lctrl 2, load.i) END
FAILS(ReadTop) __emit(lctrl 3, load.i) END
FAILS(WriteGap) __emit(lctrl 2, move.alt, stor.i) END
FAILS(ReadNegative) __emit(const.pri -4, load.i) END
FAILS(CopyToGap) __emit(lctrl 2, move.alt, addr.pri local, movs 16) END
FAILS(CopyFromGap) __emit(lctrl 2, addr.alt local, movs 16) END
FAILS(CopyIntoTop) __emit(lctrl 3, add.c -4, move.alt, addr.pri local, movs 16) END
FAILS(CompareGap) __emit(lctrl 2, addr.alt local, cmps 16) END
FAILS(FillGap) __emit(lctrl 2, move.alt, zero.pri, fill 16) END
FAILS(FillTop) __emit(lctrl 3, move.alt, zero.pri, fill 4) END
FAILS(Divide) __emit(const.pri 5, zero.alt, sdiv) END
FAILS(DivideOther) __emit(zero.pri, const.alt 5, udiv.alt) END
FAILS(BoundsNegative) __emit(const.pri -1, bounds 10) END
FAILS(StackFull) __emit(stack -1000000) END
FAILS(StackEmpty) __emit(stack 1000000) END
FAILS(HeapFull) __emit(heap 1000000) END
FAILS(HeapEmpty) __emit(heap -100000) END
FAILS(Halt) __emit(const.pri 3, halt 20) END
FAILS(HaltZero) __emit(const.pri 33, halt 0) END
forward Exit();
public Exit() { print("- Exit"); exit 44; }

main()
{
	print("opcodes start");
	Two(), One(), Constant(), Jumps(), BigShifts(0x12345678), Memory();
	printf("switch %d %d %d %d %d %d %d", Pick(cellmin), Pick(-5), Pick(0), Pick(3), Pick(4), Pick(1000000), Pick(cellmax));
	printf("far apart %d %d %d %d", FarApart(-2000000000), FarApart(-1900000000), FarApart(1900000000), FarApart(2000000000));
	printf("register %d", CallsRegister());
	printf("takes more %d", CallsTakesMore());
	new const names[][] = {"ReadGap", "ReadTop", "WriteGap", "ReadNegative", "CopyToGap", "CopyFromGap", "CopyIntoTop", "CompareGap", "FillGap", "FillTop",
		"Divide", "DivideOther", "BoundsNegative", "StackFull", "StackEmpty", "HeapFull", "HeapEmpty", "Halt", "HaltZero", "Exit"};
	for (new i; i < sizeof names; i++) printf("returned %d", CallLocalFunction(names[i], ""));
	print("opcodes end");
}
