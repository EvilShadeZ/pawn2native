// y_inline, y_functional and y_malloc: functions inside functions, with the outer function's variables.
#include "settings.inc"
#include <YSI_Coding\y_malloc>
#include <YSI_Coding\y_inline>
#include <YSI_Coding\y_functional>
#include <YSI_Extra\y_inline_timers>
#include "check.inc"

new gTimerSum, gTimerCalls;

Times(Func:cb<i>, count)
{
	for (new i = 0; i != count; ++i) @.cb(i);
	Callback_Restore(cb);
}

TimesNoRestore(Func:cb<i>, count)
{
	for (new i = 0; i != count; ++i) @.cb(i);
}

Ask(Func:cb<iis>, a, b)
{
	return @.cb(a, b, "word");
}

forward PublicOne(a, b, string:text[]);
public PublicOne(a, b, string:text[])
{
	return a * 10 + b + strlen(text);
}

Outer(start)
{
	new sum = start, text[16] = "ab";
	inline Add(i)
	{
		sum += i;
		text[0] = 'A' + i;
	}
	Times(using inline Add, 4);
	CheckText("inline changes an array", text, "Db");
	return sum;
}

OuterConst()
{
	new sum = 5, last = 0;
	inline const Add(i)
	{
		sum += i;
		last = sum;
	}
	Times(using inline Add, 4);
	#pragma unused last
	return sum;
}

OuterNoRestore()
{
	new sum = 5;
	inline Add(i)
	{
		sum += i;
	}
	TimesNoRestore(using inline Add, 4);
	return sum;
}

OuterReturn(extra)
{
	inline const Answer(a, b, string:text[])
	{
		@return a * b + extra + strlen(text);
	}
	return Ask(using inline Answer, 6, 7);
}

StartTimer(id)
{
	new count = 0;
	inline Tick()
	{
		count++;
		gTimerCalls++;
		gTimerSum += id * count;
	}
	Timer_CreateCallback(using inline Tick, 100, 3);
}

public RunTests()
{
	Check("inline changes a variable", Outer(100), 106);
	Check("const inline keeps it", OuterConst(), 5);
	Check("no restore keeps it", OuterNoRestore(), 5);
	Check("inline returns", OuterReturn(1000), 1046);
	Check("public as callback", Ask(using public PublicOne<iis>, 2, 3), 27);

	new numbers[5] = {1, 2, 3, 4, 5}, out[5];
	Map({_0 * _0}, numbers, out);
	Check("map", out[0] + out[4] * 100, 2501);
	Check("fold left", FoldL({_0 - _1}, 100, numbers), 85);
	Check("fold right", FoldR({_0 - _1}, numbers, 100), -97);

	new Alloc:mem = malloc(64);
	Check("malloc", mem != NO_ALLOC, 1);
	for (new i = 0; i != 64; ++i) mset(mem, i, i * 3);
	Check("malloc values", mget(mem, 0) + mget(mem, 63), 189);
	free(mem);

	// The function that starts them has ended before they run: they keep their own copy of id and count.
	gTimerSum = gTimerCalls = 0;
	StartTimer(1);
	StartTimer(10);
}

public FinishTests()
{
	Check("inline timer calls", gTimerCalls, 6);
	Check("inline timer sum", gTimerSum, 66);
}
