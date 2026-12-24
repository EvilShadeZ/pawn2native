// `hook function` in pp_hooks 2.3 or newer, which changes the calls to that function while the script starts.
#include <open.mp>
#include <PawnPlus>
#include <pp_hooks>

Add(a, b)
{
	printf("  Add %d %d", a, b);
	return a + b;
}
Outer(a) return Add(a, 1) * 10;
Other(a) return a - 1;

hook function Add(a, b)
{
	printf("  hook %d %d", a, b);
	return a == 5 ? 55 : HOOK_CONTINUE;
}
#include <pp_hooks>
hook function ret Add(&ret, a, b)
{
	if (a == 6) { ret = 0; return HOOK_STOP; }
	return HOOK_CONTINUE;
}

// recursive, with an early and a late hook
Down(n) return n > 0 ? Down(n - 1) + 1 : 0;
#include <pp_hooks>
hook early function Down(n)
{
	printf("  early %d", n);
	return HOOK_CONTINUE;
}
#include <pp_hooks>
hook late function Down(n)
{
	printf("  late %d", n);
	return HOOK_CONTINUE;
}

forward ByName(a);
public ByName(a) return Outer(a);

main()
{
	print("function-hooks start");
	for (new i = 4; i < 7; i++) printf("add %d, outer %d, by name %d, other %d", Add(i, 2), Outer(i), CallLocalFunction("ByName", "i", i), Other(i));
	printf("down %d", Down(2));
	print("function-hooks end");
}
