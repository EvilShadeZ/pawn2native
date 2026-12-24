// Script errors inside YSI code: only that call may stop, and everything has to work afterwards.
#include "settings.inc"
#include <YSI_Data\y_iterate>
#include <YSI_Coding\y_hooks>
#include <YSI_Coding\y_timers>
#include <YSI_Coding\y_inline>
#include "check.inc"

new gList[5], gBefore, gAfter, Iterator:Few<5>, Timer:gBad;

Get(i)
{
	return gList[i];
}

Each(Func:cb<i>, count)
{
	for (new i = 0; i != count; ++i) @.cb(i);
	Callback_Restore(cb);
}

forward OnBad(i);
hook OnBad(i)
{
	gBefore++;
	Get(i);
	gAfter++;
	return 1;
}

forward InlineBad(i);
public InlineBad(i)
{
	new sum = 0;
	inline Add(j)
	{
		gBefore++;
		sum += Get(i + j);
		gAfter++;
	}
	Each(using inline Add, 3);
	return 100 + sum;
}

forward LoopBad(size);
public LoopBad(size)
{
	foreach (new i : Few)
	{
		gBefore++;
		Get(i + size);
		gAfter++;
	}
	return 1;
}

timer BadTimer[100](i)
{
	gBefore++;
	// YSI only ends a "defer" after the function returns, so after an error it would run again and again.
	if (i == 50) stop gBad;
	Get(i);
	gAfter++;
}

public RunTests()
{
	Iter_Clear(Few);
	Iter_Add(Few, 1);
	Iter_Add(Few, 3);

	gBefore = gAfter = 0;
	CallLocalFunction("OnBad", "i", 2);
	CallLocalFunction("OnBad", "i", 5);
	CallLocalFunction("OnBad", "i", 4);
	Check("hook", gBefore * 10 + gAfter, 32);

	gBefore = gAfter = 0;
	Check("inline without an error", CallLocalFunction("InlineBad", "i", 0), 100);
	CallLocalFunction("InlineBad", "i", 3);
	Check("inline stopped at the third", gBefore * 10 + gAfter, 65);
	Check("inline works again", CallLocalFunction("InlineBad", "i", 1), 100);

	gBefore = gAfter = 0;
	CallLocalFunction("LoopBad", "i", 0);
	CallLocalFunction("LoopBad", "i", 3);
	Check("foreach", gBefore * 10 + gAfter, 43);

	gBefore = gAfter = 0;
	defer BadTimer(1);
	gBad = defer BadTimer[150](50);
	defer BadTimer[200](2);
}

public FinishTests()
{
	Check("timers", gBefore * 10 + gAfter, 32);
}
