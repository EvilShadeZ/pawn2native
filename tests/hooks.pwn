// pp_hooks 2.2 or newer: early and late hooks on callbacks, and hooks and filters on natives.
#include <open.mp>
#include <PawnPlus>
#include <pp_hooks>

forward Order(n);
forward Text(n, const text[]);

hook late Order(n) { printf("  late %d", n); return HOOK_CONTINUE; }
#include <pp_hooks>
hook late ret Order(&ret, n)
{
	printf("  late ret %d, result so far %d", n, ret);
	if (n == 1) { ret += 1000; return HOOK_STOP; }
	return HOOK_CONTINUE;
}
#include <pp_hooks>
hook late Order(n) { printf("  last %d", n); return n == 2 ? -2 : HOOK_CONTINUE; }
#include <pp_hooks>
hook Order(n) { printf("  normal %d", n); return n == 3 ? 33 : HOOK_CONTINUE; }
#include <pp_hooks>
hook early Order(n) { printf("  early %d", n); return n == 4 ? HOOK_STOP : HOOK_CONTINUE; }
#include <pp_hooks>
hook early ret Order(&ret, n)
{
	printf("  early ret %d", n);
	if (n == 5) { ret = 0; return HOOK_STOP; }
	return HOOK_CONTINUE;
}
public Order(n) { printf("  callback %d", n); return n + 10; }

#include <pp_hooks>
hook early Text(n, const text[]) { printf("  early '%s'", text); return strlen(text) == n; }
#include <pp_hooks>
hook late Text(n, const text[]) { printf("  late '%s'", text); return HOOK_CONTINUE; }
public Text(n, const text[]) { printf("  callback '%s'", text); return n * 2; }

// Each one calls the next, and the last one the native itself.
#include <pp_hooks>
hook native CreateVehicle(modelid, Float:x, Float:y, Float:z, Float:angle, colour1, colour2, respawnDelay, bool:addSiren)
{
	new id = CreateVehicle(modelid + 1, x * 2.0, y, z, angle, colour1, colour2, respawnDelay, addSiren);
	printf("  vehicle hook: model %d at %.1f gives %d", modelid, x, id);
	return id;
}
#include <pp_hooks>
hook native strval(const text[]) { printf("  normal native '%s'", text); return strval(text) + 1; }
#include <pp_hooks>
hook early native strval(const text[]) { printf("  early native '%s'", text); return text[0] == '-' ? -1 : strval(text) * 10; }
#include <pp_hooks>
hook late native strval(const text[]) { printf("  late native '%s'", text); return strval(text) + 5; }
// changes an argument that the caller gets back
#include <pp_hooks>
hook native GetVehicleZAngle(vehicleid, &Float:angle)
{
	new r = GetVehicleZAngle(vehicleid, angle);
	angle += 0.5;
	return r;
}

#include <pp_hooks>
hook filter SetVehicleVirtualWorld(&result, &vehicleid, &world) { printf("  filter world %d", world); world *= 2; return HOOK_CONTINUE; }
#include <pp_hooks>
hook filter out GetVehicleVirtualWorld(&result, &vehicleid) { printf("  filter out %d", result); result += 7; return HOOK_CONTINUE; }
#include <pp_hooks>
hook filter SetVehicleHealth(&result, &vehicleid, &Float:health) { result = 42; return HOOK_STOP; }

natives(const when[])
{
	print(when);
	new vehicle = CreateVehicle(411, 10.0, 0.0, 3.0, 90.0, 1, 1, -1), Float:x, Float:y, Float:z, Float:angle, Float:health;
	GetVehiclePos(vehicle, x, y, z);
	new r = _:GetVehicleZAngle(vehicle, angle);
	printf("vehicle %d model %d at %.1f angle %.1f result %d", vehicle, GetVehicleModel(vehicle), x, angle, r);
	printf("strval %d", strval("7"));
	printf("stopped %d", strval("-7"));
	SetVehicleVirtualWorld(vehicle, 5);
	printf("world %d", GetVehicleVirtualWorld(vehicle));
	r = _:SetVehicleHealth(vehicle, 1.0);
	GetVehicleHealth(vehicle, health);
	printf("health result %d, still %.0f", r, health);
	DestroyVehicle(vehicle);
}

forward Timer();
public Timer()
{
	natives("in a timer");
	print("hooks end");
}

public OnGameModeInit()
{
	print("hooks start");
	printf("late hooks on callbacks: %d", PPHooks_LateSupported());
	natives("in OnGameModeInit");
	return 1;
}

main()
{
	for (new n = 0; n < 6; n++)
	{
		printf("order %d", n);
		new r = CallLocalFunction("Order", "i", n);
		printf("result %d, pawnplus %d", r, pawn_call_public("Order", "d", n));
	}
	printf("text %d", CallLocalFunction("Text", "is", 3, "four"));
	printf("text %d", CallLocalFunction("Text", "is", 4, "four"));
	SetTimer("Timer", 100, false);
}
