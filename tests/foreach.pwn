// pp_foreach: every loop form, changing an iterator inside its loop, nested loops, and the built-in iterators with NPCs as players.
#include <open.mp>
#include <PawnPlus>
#include <pp_foreach>
#include <pp_hooks>

new Iterator:Some<20>;
new Iterator:Team[3]<10>;
new gFirst, gSecond;

forward Joined();
forward Left();
forward Finish();

show(const what[])
{
	new line[128];
	foreach (new i : Some) format(line, sizeof line, "%s %d", line, i);
	printf("%s:%s (count %d first %d last %d)", what, line, Iter_Count(Some), Iter_First(Some), Iter_Last(Some));
}

refill()
{
	Iter_Clear(Some);
	new values[] = {7, 3, 19, 0, 12, 4};
	for (new i = 0; i < sizeof values; i++) Iter_Add(Some, values[i]);
}

// leaves the function from inside a loop, with a local array to clean up
findAbove(limit)
{
	new space[8];
	foreach (new i : Some)
	{
		space[i % 8] = i;
		if (i > limit) return space[i % 8];
	}
	return -1;
}

loops()
{
	show("empty");
	refill();
	show("filled");
	printf("add again %d, out of range %d %d, contains %d %d", Iter_Add(Some, 7), Iter_Add(Some, 20), Iter_Add(Some, -1), Iter_Contains(Some, 12), Iter_Contains(Some, 13));
	foreach (new i : Reverse(Some)) printf("reverse %d", i);
	new old, Float:sum;
	foreach (old : Some) sum += old * 0.5;
	printf("existing variable ends at %d, sum %.1f", old, sum);
	foreach (Some, o)
	{
		printf("old form %d", o);
		if (o > 3) break;
	}
	foreach (new Text3D:t : Some) if (_:t == 12) printf("tag %d", _:t);
	foreach (new i : Some)
	{
		if (i & 1) continue;
		printf("even %d", i);
	}
	printf("above 5: %d, above 50: %d", findAbove(5), findAbove(50));

	foreach (new i : Some)
	{
		printf("at %d", i);
		if (i == 3) Iter_Remove(Some, 3), Iter_Remove(Some, 4), Iter_Remove(Some, 7);
		if (i == 12) Iter_Add(Some, 15), Iter_Add(Some, 1);
	}
	show("changed inside the loop");
	foreach (new i : Some) if (i > 0) Iter_SafeRemove(Some, i, i);
	show("safe remove");
	refill();
	foreach (new i : Some)
	{
		printf("clear at %d", i);
		Iter_Clear(Some);
	}
	show("cleared inside the loop");
	printf("alloc %d %d, free %d, random %d", Iter_Alloc(Some), Iter_Alloc(Some), Iter_Free(Some), Iter_Random(Some) >= 0);

	Iter_Init(Team);
	for (new i = 0; i < 10; i++) Iter_Add(Team[i % 3], i);
	for (new t = 0; t < 3; t++)
		foreach (new a : Team[t])
			foreach (new b : Team[(t + 1) % 3])
				if (a + b == 9) printf("team %d: %d and %d", t, a, b);
	printf("next %d prev %d", Iter_Next(Team[0], 3), Iter_Prev(Team[0], 3));
}

#include <pp_hooks>
hook OnPlayerConnect(playerid)
{
	printf("connect, in Character %d", Iter_Contains(Character, playerid));
	return 1;
}

#include <pp_hooks>
hook OnPlayerDisconnect(playerid, reason)
{
	printf("disconnect, in Character %d", Iter_Contains(Character, playerid));
	return 1;
}

characters(const what[])
{
	new n, first, second;
	foreach (new i : Character) n++, first += _:(i == gFirst), second += _:(i == gSecond);
	printf("%s: %d characters, first %d second %d, players %d npcs %d", what, n, first, second, Iter_Count(Player), Iter_Count(NPC));
}

main()
{
	print("foreach start");
	loops();
	new vehicles[3];
	for (new i = 0; i < 3; i++) vehicles[i] = CreateVehicle(411, 10.0 * i, 0.0, 3.0, 0.0, 1, 1, -1);
	DestroyVehicle(vehicles[1]);
	foreach (new v : Vehicle) printf("vehicle %d model %d", v, GetVehicleModel(v));
	new actor = CreateActor(1, 0.0, 0.0, 3.0, 0.0);
	foreach (new a : Actor) printf("actor %d", _:(a == actor));
	DestroyActor(actor);
	printf("actors %d", Iter_Count(Actor));
	gFirst = NPC_Create("loop_one"), gSecond = NPC_Create("loop_two");
	SetTimer("Joined", 300, false);
}

public Joined()
{
	characters("joined");
	foreach (new i : Character) if (i == gFirst) NPC_Destroy(i);
	SetTimer("Left", 300, false);
}

public Left()
{
	characters("one left");
	NPC_Destroy(gSecond);
	SetTimer("Finish", 300, false);
}

public Finish()
{
	characters("both left");
	print("foreach end");
}
