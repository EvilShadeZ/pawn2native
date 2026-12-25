// A native of an unknown plugin (pause-plugin.cpp) that pauses the script. run-legacy.sh compiles it with and without --pauses PauseFor.
#include <open.mp>
native PauseFor(ticks, result);

new gStep, gList[50];

loop(n)
{
	new x;
	for (new i = 0; i < n; i++) x += gList[i % 50] ^ i;
	return x;
}
inner(n)
{
	new text[16], a = n * 3;
	format(text, sizeof text, "n%d", n);
	new got = PauseFor(2, n + 100);
	printf("  inner %d %s %d", got, text, a);
	if (n > 1) got += inner(n - 1);
	return got + a;
}
forward Plain(); public Plain()
{
	new a = 7, before = loop(1000);
	print("Plain");
	new got = PauseFor(1, 42);
	printf("  after %d %d %d", got, a, before == loop(1000));
	for (new i = 0; i < 3; i++) printf("  round %d: %d", i, PauseFor(1, i * i));
	print("  Plain done");
	return a;
}
forward Nested(); public Nested()
{
	print("Nested");
	new x = inner(3), y = inner(1);
	printf("  Nested done %d %d", x, y);
}
forward Fails(); public Fails()
{
	print("Fails");
	new i = PauseFor(1, 60);
	printf("  index %d", i);
	gList[i] = 1;
	print("  not reached");
}
forward Between(); public Between() printf("  Between %d", loop(10));
forward Speed(); public Speed()
{
	new x, s = GetTickCount();
	for (new k = 0; k < 100; k++) for (new i = 0; i < 50000; i++) x += gList[i % 50] ^ i;
	new before = GetTickCount() - s;
	PauseFor(1, 0);
	s = GetTickCount();
	for (new k = 0; k < 100; k++) for (new i = 0; i < 50000; i++) x += gList[i % 50] ^ i;
	new after = GetTickCount() - s;
	#if defined SHOW_SPEED
		printf("SPEED before %d after %d (%d)", before, after, x);
	#else
		printf("  Speed %d", x + 0 * (before + after));
	#endif
}
forward Step(); public Step()
{
	switch (gStep++)
	{
		case 0: SetTimer("Plain", 1, false);
		case 1: SetTimer("Nested", 1, false);
		case 2: SetTimer("Between", 5, false), SetTimer("Fails", 1, false);
		case 3: SetTimer("Speed", 1, false);
		case 4: print("sleeps end");
	}
}
main()
{
	print("sleeps start");
	for (new i = 0; i < sizeof gList; i++) gList[i] = i * 5;
	SetTimer("Step", 400, true);
}
