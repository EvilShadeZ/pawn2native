// Uses the real includes and real open.mp components and plugins.
#include <open.mp>
#include <sscanf2>
#include <streamer>

forward OnPocTimer(id, const text[]);
forward OnPocRemote(a, Float:b);

public OnPocTimer(id, const text[])
{
	static calls;
	printf("timer %d '%s' call %d", id, text, ++calls);
	if (calls == 3)
	{
		new grid[4], i = 4;
		if (random(1) == 0) printf("before bad index");
		grid[i] = 1;
		print("NOT REACHED");
	}
	return 1;
}

public OnPocRemote(a, Float:b)
{
	printf("remote %d %.2f", a, b);
	return a + 1;
}

main()
{
	print("components start");
	new v = CreateVehicle(411, 10.5, -20.25, 3.0, 90.0, 1, 2, -1);
	new Float:x, Float:y, Float:z;
	new ok = GetVehiclePos(v, x, y, z);
	printf("vehicle %d ok %d model %d pos %.2f %.2f %.2f", v, ok, GetVehicleModel(v), x, y, z);
	SetVehicleHealth(v, 432.5);
	GetVehicleHealth(v, x);
	printf("health %.1f destroyed %d valid %d", x, DestroyVehicle(v), IsValidVehicle(v));

	SetSVarInt("poc", 77);
	SetSVarString("pocs", "stored text");
	new s[32];
	GetSVarString("pocs", s, sizeof s);
	printf("svar %d '%s'", GetSVarInt("poc"), s);

	new num, Float:f, word[16];
	new r = sscanf("12 3.5 banana", "dfs[16]", num, f, word);
	printf("sscanf %d: %d %.2f %s", r, num, f, word);

	new obj = CreateDynamicObject(1337, 1.0, 2.0, 3.0, 0.0, 0.0, 45.0);
	GetDynamicObjectPos(obj, x, y, z);
	printf("streamer object %d valid %d pos %.1f %.1f %.1f count %d", obj, IsValidDynamicObject(obj), x, y, z, CountDynamicObjects());
	DestroyDynamicObject(obj);

	format(s, sizeof s, "%s-%05d", "fmt", 42);
	printf("format %s sqrt %.4f", s, floatsqroot(2.0));
	printf("remote returned %d", CallRemoteFunction("OnPocRemote", "df", 5, 1.25));
	SetTimerEx("OnPocTimer", 50, true, "ds", 9, "from timer");
}
