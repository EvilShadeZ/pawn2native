// The filterscript for pair.pwn.
#define FILTERSCRIPT
#include "settings.inc"
#include <YSI_Coding\y_hooks>
#include <YSI_Coding\y_remote>

new gShared;

remotefunc PairAdd(value, const string:text[]);

remotefunc SideTwice(value)
{
	return value * 2;
}

remotefunc SideAskBack(value, const string:text[])
{
	return 1000 + broadcastfunc PairAdd(value, text);
}

forward OnShared(value);
hook OnShared(value)
{
	gShared += value * 10;
	return 1;
}

forward SideShared();
public SideShared()
{
	new value = gShared;
	gShared = 0;
	return value;
}
