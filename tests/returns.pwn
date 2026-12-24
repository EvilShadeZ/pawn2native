// Return values: from callbacks to whoever called them, and through pp_hooks: HOOK_CONTINUE, HOOK_STOP, other values and &ret.
#include <open.mp>
#include <PawnPlus>
#include <pp_hooks>

forward Plain(n);
forward Float:Half(Float:f);
forward Nothing(n);
forward Changes(n, &out, text[]);
forward OnAsk(n);
forward OnAskText(n, const text[]);
forward OnOnlyHooks(n);
forward OnDialogOnly(n);
DEFINE_HOOK_RETURN(OnDialogOnly, 0)

public Plain(n) return n * 3;
public Float:Half(Float:f) return f / 2.0;
public Nothing(n) { if (n > 5) return 9; return 0; }
public Changes(n, &out, text[]) { out = n + 1; text[0] = 'X'; return out * 2; }

// Plain hooks: 0 goes on, anything else stops and is the result.
#include <pp_hooks>
hook OnAsk(n)
{
	printf("  first hook %d", n);
	switch (n)
	{
		case 1: return HOOK_STOP;
		case 2: return 77;
		case 3: return -5;
	}
	return HOOK_CONTINUE;
}
#include <pp_hooks> // gives the next hooks their own names
hook OnAsk(n)
{
	printf("  second hook %d", n);
	return n == 4 ? 44 : HOOK_CONTINUE;
}
#include <pp_hooks>
// Ret hooks: the result is `ret`, and the hook's own return value only says whether to go on.
hook ret OnAsk(&ret, n)
{
	printf("  ret hook %d", n);
	switch (n)
	{
		case 5: { ret = 500; return HOOK_STOP; }
		case 6: { ret = 600; return HOOK_CONTINUE; }
		case 7: { ret = 0; return HOOK_STOP; }
		case 8: { ret = -8; return HOOK_STOP; }
		case 9: return HOOK_STOP; // stops without a result
		case 10: { change(ret, 1000); return HOOK_STOP; }
	}
	return HOOK_CONTINUE;
}
#include <pp_hooks>
hook ret OnAsk(&ret, n)
{
	printf("  second ret hook %d", n);
	if (n == 11) { ret = n * 100; ret += n; return HOOK_STOP; }
	return HOOK_CONTINUE;
}
public OnAsk(n)
{
	printf("  callback %d", n);
	return n + 200;
}
change(&value, to) { value = to + 1; }

#include <pp_hooks>
hook ret OnAskText(&ret, n, const text[])
{
	ret = strlen(text) * n;
	return n == 2 ? HOOK_STOP : HOOK_CONTINUE;
}
// Hooks with fewer parameters than the callback.
#include <pp_hooks>
hook OnAskText(n)
{
	printf("  one parameter %d", n);
	return n == 3 ? 33 : HOOK_CONTINUE;
}
#include <pp_hooks>
hook OnAskText()
{
	print("  no parameters");
	return HOOK_CONTINUE;
}
#include <pp_hooks>
hook ret OnAskText(&ret)
{
	print("  only ret");
	ret = 70;
	return HOOK_CONTINUE;
}
public OnAskText(n, const text[])
{
	printf("  callback %d '%s'", n, text);
	return strval(text);
}

// There is no public with these names.
#include <pp_hooks>
hook OnOnlyHooks(n) return n == 1 ? 11 : HOOK_CONTINUE;
#include <pp_hooks>
hook ret OnOnlyHooks(&ret, n)
{
	if (n == 2) { ret = 22; return HOOK_STOP; }
	return HOOK_CONTINUE;
}
#include <pp_hooks>
hook OnDialogOnly(n) return n;

#include <pp_hooks>
hook native GetTickCount()
{
	return 1234;
}
#include <pp_hooks>
hook native SetGameModeText(const string[])
{
	printf("  native hook '%s'", string);
	return _:SetGameModeText(string) + 40;
}

main()
{
	print("returns start");
	printf("plain %d %d, remote %d, direct %d", CallLocalFunction("Plain", "i", 7), CallLocalFunction("Plain", "i", -7), CallRemoteFunction("Plain", "i", 8), Plain(9));
	printf("float %.2f %.2f", Float:CallLocalFunction("Half", "f", 5.0), Half(3.0));
	printf("nothing %d %d, missing %d", CallLocalFunction("Nothing", "i", 1), CallLocalFunction("Nothing", "i", 6), CallLocalFunction("Missing", "i", 6));
	new out = 1, text[8] = "abc";
	printf("pawnplus %d", pawn_call_public("Plain", "d", 5));
	new r = Changes(4, out, text);
	printf("by reference %d %d %s", r, out, text);
	for (new n = 0; n <= 11; n++)
	{
		printf("ask %d", n);
		printf("result %d", CallLocalFunction("OnAsk", "i", n));
	}
	printf("remote result %d %d", CallRemoteFunction("OnAsk", "i", 5), CallRemoteFunction("OnAsk", "i", 0));
	printf("pawnplus result %d", pawn_call_public("OnAsk", "d", 5));
	for (new n = 0; n < 4; n++) printf("text result %d", CallLocalFunction("OnAskText", "is", n, "321"));
	for (new n = 0; n < 3; n++) printf("only hooks %d, default 0: %d", CallLocalFunction("OnOnlyHooks", "i", n), CallLocalFunction("OnDialogOnly", "i", n));
	printf("native hooks %d %d", GetTickCount(), _:SetGameModeText("mode"));
	print("returns end");
}
