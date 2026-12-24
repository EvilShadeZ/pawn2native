// Two scripts with YSI at once, calling each other with y_remote. The other one is pair_side.pwn, a filterscript.
#include "settings.inc"
#include <YSI_Coding\y_hooks>
#include <YSI_Coding\y_remote>
#include "check.inc"

new gCalls, gShared;

// Answered by the other script.
remotefunc SideTwice(value);
remotefunc SideAskBack(value, const string:text[]);

remotefunc PairAdd(value, const string:text[])
{
	gCalls++;
	return value + strlen(text);
}

// Both scripts hook this one.
forward OnShared(value);
hook OnShared(value)
{
	gShared += value;
	return 1;
}

public RunTests()
{
	gCalls = gShared = 0;
}

public FinishTests()
{
	Check("asks the other script", broadcastfunc SideTwice(21), 42);
	Check("which asks back", broadcastfunc SideAskBack(100, "four"), 1104);
	Check("called once", gCalls, 1);
	CallRemoteFunction("OnShared", "i", 5);
	Check("hook here", gShared, 5);
	Check("hook there", CallRemoteFunction("SideShared", ""), 50);
}
