// y_iterate, y_bit, y_va and y_stringhash.
#include "settings.inc"
#include <YSI_Data\y_iterate>
#include <YSI_Data\y_bit>
#include <YSI_Coding\y_va>
#include <YSI_Coding\y_stringhash>
#include "check.inc"

new
	Iterator:Numbers<50>,
	Iterator:PerOwner[4]<50>,
	BitArray:gBits<100>;

// 1, 2, 4, 8, ... up to max.
iterfunc stock Doubles[cellmin](cur, max)
{
	if (cur == cellmin) return 1;
	return cur * 2 > max ? cellmin : cur * 2;
}

Total(...)
{
	new sum;
	for (new i = 0; i != numargs(); ++i) sum += getarg(i);
	return sum;
}

PassAll(...)
{
	return Total(___(0));
}

PassRest(skip, const name[], ...)
{
	return skip + strlen(name) + Total(1, ___(2));
}

FormatDots(out[], size, const text[], ...)
{
	return format(out, size, text, ___(3));
}

FormatOld(out[], size, const text[], va_args<>)
{
	return va_format(out, size, text, va_start<3>);
}

ByHash(const word[])
{
	switch (YHash(word))
	{
		case _H<gun>: return 1;
		case _H<health>: return 2;
	}
	return 0;
}

public RunTests()
{
	new sum, text[64];
	Iter_Clear(Numbers);
	Iter_Add(Numbers, 40);
	Iter_Add(Numbers, 3);
	Iter_Add(Numbers, 17);
	Iter_Add(Numbers, 17);
	Check("count", Iter_Count(Numbers), 3);
	foreach (new i : Numbers) sum = sum * 100 + i;
	Check("in order", sum, 31740);
	Check("free slot", Iter_Free(Numbers), 0);
	Check("contains", Iter_Contains(Numbers, 17), 1);
	foreach (new i : Numbers)
	{
		if (i == 17) Iter_Remove(Numbers, i);
	}
	sum = 0;
	foreach (new i : Reverse(Numbers)) sum = sum * 100 + i;
	Check("backwards, one removed", sum, 4003);
	new r = Iter_Random(Numbers);
	Check("random one", r == 3 || r == 40, 1);

	Iter_Init(PerOwner);
	Iter_Add(PerOwner[1], 5);
	Iter_Add(PerOwner[1], 6);
	Iter_Add(PerOwner[3], 7);
	sum = 0;
	foreach (new i : PerOwner[1]) sum = sum * 10 + i;
	Check("array of iterators", sum * 10 + Iter_Count(PerOwner[3]), 561);
	sum = 0;
	foreach (new i : Range(2, 12, 3)) sum += i;
	Check("range", sum, 26);
	sum = 0;
	foreach (new i : Doubles(100)) sum += i;
	Check("own iterator function", sum, 127);

	Bit_SetAll(gBits, false);
	Bit_Set(gBits, 0, true);
	Bit_Set(gBits, 31, true);
	Bit_Set(gBits, 99, true);
	Bit_Vet(gBits, 31);
	Check("bits", _:Bit_Get(gBits, 0) + _:Bit_Get(gBits, 31) * 10 + _:Bit_Get(gBits, 99) * 100, 101);
	sum = 0;
	foreach (new i : Bits(gBits)) sum += i;
	Check("foreach bits", sum, 99);

	Check("pass all parameters", PassAll(1, 20, 300), 321);
	Check("pass the rest", PassRest(1000, "four", 10, 20), 1035);
	FormatDots(text, sizeof (text), "%d %s %.2f", 12, "abc", 1.25);
	CheckText("format with ___", text, "12 abc 1.25");
	FormatOld(text, sizeof (text), "%d %s %.2f", 34, "def", 2.5);
	CheckText("format with va_start", text, "34 def 2.50");

	Check("string hash", ByHash("gun") + ByHash("health") * 10 + ByHash("car") * 100, 21);
}

public FinishTests()
{
}
