// y_iterate, y_hooks, y_timers and y_commands with players. NPCs stand in for them, so nobody has to join.
#include "settings.inc"
#include <YSI_Data\y_iterate>
#include <YSI_Coding\y_hooks>
#include <YSI_Coding\y_timers>
#include <YSI_Visual\y_commands>
#include "check.inc"

new gFirst = INVALID_PLAYER_ID, gSecond = INVALID_PLAYER_ID, gJoined, gLeft, gTicks[MAX_PLAYERS], gCommand[64], gRound;

hook OnPlayerConnect(playerid)
{
	gJoined++;
	return Y_HOOKS_CONTINUE_RETURN_1;
}

hook OnPlayerDisconnect(playerid, reason)
{
	gLeft++;
	return Y_HOOKS_CONTINUE_RETURN_1;
}

ptask EachPlayer[200](playerid)
{
	gTicks[playerid]++;
}

YCMD:greet(playerid, params[], help)
{
	format(gCommand, sizeof (gCommand), "%d [%s] %d", _:(playerid == gFirst), params, help);
	return 1;
}

YCMD:hello(playerid, params[], help) = greet;

public RunTests()
{
	gJoined = 0;
	gRound++;
	gFirst = NPC_Create(gRound == 1 ? "ysi_one" : "ysi_three");
	gSecond = NPC_Create(gRound == 1 ? "ysi_two" : "ysi_four");
	gTicks[gFirst] = gTicks[gSecond] = 0;
}

public FinishTests()
{
	Check("joined", gJoined, 2);
	new count, sum;
	foreach (new i : Character)
	{
		count++;
		sum += _:(i == gFirst) + _:(i == gSecond) * 10;
	}
	Check("foreach finds both", count * 100 + sum, 211);

	gCommand[0] = EOS;
	Command_ReProcess(gFirst, "/greet some words", false);
	CheckText("command", gCommand, "1 [some words] 0");
	Command_ReProcess(gSecond, "/hello again", false);
	CheckText("other name", gCommand, "0 [again] 0");
	Command_ReProcess(gFirst, "/greet", true);
	CheckText("help", gCommand, "1 [] 1");

	// 1.5 seconds: 7 times each, or a few less.
	Check("ptask ran for both", 4 <= gTicks[gFirst] <= 9 && 4 <= gTicks[gSecond] <= 9, 1);

	// They leave a moment later, so this counts the ones from the round before.
	Check("left", gLeft, gRound == 1 ? 0 : 2);
	NPC_Destroy(gSecond);
	NPC_Destroy(gFirst);
}
