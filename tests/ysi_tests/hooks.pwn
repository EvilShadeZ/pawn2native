// y_hooks: callback hooks, their order and return values (always 0 or 1), states, renamed callbacks and hooked functions.
#include "settings.inc"
#include <YSI_Coding\y_hooks>
#include "check.inc"

new gOrder[64];

Note(const what[])
{
	strcat(gOrder, what);
}

// Two hooks and the callback itself run in this order.
forward OnThreeParts(value);
hook OnThreeParts(value)
{
	Note("a");
	return Y_HOOKS_CONTINUE_RETURN_1;
}
hook OnThreeParts@2(value)
{
	Note("b");
	return Y_HOOKS_CONTINUE_RETURN_1;
}
public OnThreeParts(value)
{
	Note("c");
	return 1;
}

// A hook that stops the ones after it.
forward OnStopped(value);
hook OnStopped(value)
{
	Note("x");
	if (value == 1) return Y_HOOKS_BREAK_RETURN_1;
	if (value == 2) return Y_HOOKS_BREAK_RETURN_0;
	return Y_HOOKS_CONTINUE_RETURN_1;
}
public OnStopped(value)
{
	Note("y");
	return 0;
}

// Only a hook, no callback.
forward OnOnlyHook(a, Float:b, const c[]);
hook OnOnlyHook(a, Float:b, const c[])
{
	new text[32];
	format(text, sizeof (text), "%d %.1f %s", a, b, c);
	Note(text);
	return 1;
}

// Shortened names.
DEFINE_HOOK_REPLACEMENT__(Something, Smt);
forward OnSomethingHappens(value);
hook OnSmtHappens(value)
{
	Note("short");
	return 1;
}
public OnSomethingHappens(value)
{
	Note(" long");
	return 1;
}

// Hooked functions: a script function and a native.
stock Twice(value)
{
	return value * 2;
}
hook function Twice(value)
{
	return continue(value + 1) + 100;
}
hook native strval(const string[])
{
	return continue(string) + 1000;
}

public RunTests()
{
	gOrder[0] = EOS;
	Check("three parts returns", CallLocalFunction("OnThreeParts", "i", 5), 1);
	CheckText("three parts order", gOrder, "abc");

	gOrder[0] = EOS;
	Check("not stopped", CallLocalFunction("OnStopped", "i", 0), 0);
	Check("stopped with 1", CallLocalFunction("OnStopped", "i", 1), 1);
	Check("stopped with 0", CallLocalFunction("OnStopped", "i", 2), 0);
	CheckText("stopped order", gOrder, "xyxx");

	gOrder[0] = EOS;
	Check("only a hook", CallLocalFunction("OnOnlyHook", "ifs", 3, 1.5, "text"), 1);
	CheckText("hook parameters", gOrder, "3 1.5 text");

	gOrder[0] = EOS;
	CallLocalFunction("OnSomethingHappens", "i", 1);
	CheckText("short name", gOrder, "short long");

	Check("hooked function", Twice(4), 110);
	Check("hooked native", strval("23"), 1023);
}

public FinishTests()
{
}
