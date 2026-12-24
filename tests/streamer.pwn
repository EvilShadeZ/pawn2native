// The streamer plugin. It sees callbacks before the script does and calls the script's own ones. An NPC stands in for the player.
#include <open.mp>
#include <streamer>

new gNpc = INVALID_PLAYER_ID, gArea, gCP, gRaceCP, gPickup, gObject, gStep;

forward Step();

public OnPlayerConnect(playerid)
{
	printf("OnPlayerConnect %d", playerid == gNpc || gNpc == INVALID_PLAYER_ID);
	return 1;
}
public OnPlayerDisconnect(playerid, reason)
{
	printf("OnPlayerDisconnect %d", playerid == gNpc);
	return 1;
}
public OnPlayerSpawn(playerid)
{
	printf("OnPlayerSpawn %d", playerid == gNpc);
	return 1;
}
public OnPlayerEnterDynamicArea(playerid, areaid)
{
	printf("enter area %d %d inside %d", playerid == gNpc, areaid == gArea, IsPlayerInDynamicArea(playerid, areaid));
	return 1;
}
public OnPlayerLeaveDynamicArea(playerid, areaid)
{
	printf("leave area %d %d inside %d", playerid == gNpc, areaid == gArea, IsPlayerInDynamicArea(playerid, areaid));
	return 1;
}
public OnPlayerEnterDynamicCP(playerid, checkpointid)
{
	printf("enter checkpoint %d %d", playerid == gNpc, checkpointid == gCP);
	return 1;
}
public OnPlayerLeaveDynamicCP(playerid, checkpointid)
{
	printf("leave checkpoint %d %d", playerid == gNpc, checkpointid == gCP);
	return 1;
}
public OnPlayerEnterDynamicRaceCP(playerid, checkpointid)
{
	printf("enter race checkpoint %d %d", playerid == gNpc, checkpointid == gRaceCP);
	return 1;
}
public OnPlayerLeaveDynamicRaceCP(playerid, checkpointid)
{
	printf("leave race checkpoint %d %d", playerid == gNpc, checkpointid == gRaceCP);
	return 1;
}
public OnPlayerPickUpDynamicPickup(playerid, pickupid)
{
	printf("pick up %d %d", playerid == gNpc, pickupid == gPickup);
	return 1;
}
public OnDynamicObjectMoved(objectid)
{
	new Float:x, Float:y, Float:z;
	GetDynamicObjectPos(objectid, x, y, z);
	printf("object moved %d to %.1f %.1f %.1f", objectid == gObject, x, y, z);
	return 1;
}
// The script's own ones must still run when the streamer has seen them.
public OnPlayerEnterCheckpoint(playerid) { print("OnPlayerEnterCheckpoint"); return 1; }
public OnPlayerLeaveCheckpoint(playerid) { print("OnPlayerLeaveCheckpoint"); return 1; }
public OnPlayerEnterRaceCheckpoint(playerid) { print("OnPlayerEnterRaceCheckpoint"); return 1; }
public OnPlayerLeaveRaceCheckpoint(playerid) { print("OnPlayerLeaveRaceCheckpoint"); return 1; }

public OnPlayerPickUpPickup(playerid, pickupid) { printf("OnPlayerPickUpPickup %d", pickupid); return 1; }

move(Float:x)
{
	printf("visible: checkpoint %d race checkpoint %d", Streamer_IsItemVisible(gNpc, STREAMER_TYPE_CP, gCP), Streamer_IsItemVisible(gNpc, STREAMER_TYPE_RACE_CP, gRaceCP));
	NPC_SetPos(gNpc, x, 0.0, 3.0);
	Streamer_Update(gNpc);
}

public Step()
{
	printf("step %d", ++gStep);
	switch (gStep)
	{
		case 1: gNpc = NPC_Create("streamed");
		case 2:
		{
			NPC_Spawn(gNpc);
			// The streamer leaves everything off for NPCs.
			for (new type = 0; type < STREAMER_MAX_TYPES; type++) Streamer_ToggleItemUpdate(gNpc, type, true);
		}
		case 3: move(100.0);
		case 4: move(0.0);
		case 5: move(200.0);
		case 6:
		{
			// Only a real client reports these, so call them like the server does. The streamer listens to them too.
			CallLocalFunction("OnPlayerEnterCheckpoint", "i", gNpc);
			CallLocalFunction("OnPlayerLeaveCheckpoint", "i", gNpc);
			move(300.0);
		}
		case 7:
		{
			CallLocalFunction("OnPlayerEnterRaceCheckpoint", "i", gNpc);
			CallLocalFunction("OnPlayerLeaveRaceCheckpoint", "i", gNpc);
			move(400.0);
		}
		case 8:
		{
			for (new i = 0; i < 5; i++) CallLocalFunction("OnPlayerPickUpPickup", "ii", gNpc, i);
			move(0.0);
		}
		case 9: NPC_Destroy(gNpc);
		case 10: { print("streamer end"); return; }
	}
	SetTimer("Step", 400, false);
}

main()
{
	print("streamer start");
	gArea = CreateDynamicCircle(100.0, 0.0, 10.0);
	gCP = CreateDynamicCP(200.0, 0.0, 3.0, 5.0);
	gRaceCP = CreateDynamicRaceCP(CP_TYPE_GROUND_NORMAL, 300.0, 0.0, 3.0, 310.0, 0.0, 3.0, 5.0);
	gPickup = CreateDynamicPickup(1274, 1, 400.0, 0.0, 3.0);
	gObject = CreateDynamicObject(1337, 0.0, 50.0, 3.0, 0.0, 0.0, 0.0);
	printf("items %d %d %d", Streamer_CountItems(STREAMER_TYPE_OBJECT), Streamer_CountItems(STREAMER_TYPE_CP), Streamer_CountItems(STREAMER_TYPE_AREA));
	new Float:x;
	Streamer_GetFloatData(STREAMER_TYPE_CP, gCP, E_STREAMER_X, x);
	printf("checkpoint x %.1f, move %d ms", x, MoveDynamicObject(gObject, 1.0, 50.0, 3.0, 10.0));
	SetTimer("Step", 300, false);
}
