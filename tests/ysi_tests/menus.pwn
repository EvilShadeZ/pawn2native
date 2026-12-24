// y_groups and y_dialog. NPCs stand in for players, and the dialog answers are sent by hand.
#include "settings.inc"
#include <YSI_Coding\y_inline>
#include <YSI_Players\y_groups>
#include <YSI_Visual\y_commands>
#include <YSI_Visual\y_dialog>
#include "check.inc"

new gPlayer = INVALID_PLAYER_ID, gOther = INVALID_PLAYER_ID, gRound, gAnswer[64], gSecret, Group:gMuted = INVALID_GROUP;

YCMD:secret(playerid, params[], help)
{
	gSecret++;
	return 1;
}

Answer(playerid, response, listitem, const text[])
{
	CallLocalFunction("OnDialogResponse", "iiiis", playerid, Dialog_Get(playerid), response, listitem, text);
}

AskPlayer(playerid, number)
{
	inline Response(response, listitem, string:text[])
	{
		format(gAnswer, sizeof (gAnswer), "%d %d %d %s", number, response, listitem, text);
	}
	Dialog_ShowCallback(playerid, using inline Response, DIALOG_STYLE_INPUT, "Title", "Text", "OK", "Cancel");
}

public RunTests()
{
	gRound++;
	gPlayer = NPC_Create(gRound == 1 ? "ysi_five" : "ysi_seven");
	gOther = NPC_Create(gRound == 1 ? "ysi_six" : "ysi_eight");
}

public FinishTests()
{
	if (gRound == 1)
	{
		gMuted = Group_Create("muted");
		Group_SetCommand(gMuted, YCMD:secret, DENY);
	}
	Check("group exists", Group_IsValid(gMuted), 1);
	Group_SetPlayer(gMuted, gPlayer, true);
	Check("in the group", Group_GetPlayer(gMuted, gPlayer), 1);
	Check("not in the group", Group_GetPlayer(gMuted, gOther), 0);

	gSecret = 0;
	Command_ReProcess(gPlayer, "/secret", false);
	Check("command denied for the group", gSecret, 0);
	Command_ReProcess(gOther, "/secret", false);
	Check("allowed for others", gSecret, 1);

	gAnswer[0] = EOS;
	AskPlayer(gPlayer, 42);
	Answer(gPlayer, 1, -1, "typed");
	CheckText("dialog answer", gAnswer, "42 1 -1 typed");
	AskPlayer(gPlayer, 43);
	AskPlayer(gOther, 44);
	Answer(gPlayer, 0, 3, "second");
	CheckText("dialog per player", gAnswer, "43 0 3 second");
	Answer(gOther, 1, 5, "third");
	CheckText("the other one", gAnswer, "44 1 5 third");

	NPC_Destroy(gPlayer);
	NPC_Destroy(gOther);
}
