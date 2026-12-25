// Everyday script mistakes for reports.py, which has the list of what each one must report. "fails:" marks the line it has to name.
#include <open.mp>

new gList[10], gGrid[3][4], gText[16], gScore[MAX_PLAYERS], gOne[1];
new gZero, gSink;

ReadAt(i) return gList[i]; // fails: ReadBelow ReadAbove ReadFarBelow ReadFarAbove InsideCall InsideRemote TwoCallsDeep
WriteAt(i, value) gList[i] = value; // fails: WriteBelow WriteAbove
Local(i)
{
	new list[5];
	list[i] = 1; // fails: LocalBelow LocalAbove
	return list[0];
}
Grid(row, column) return gGrid[row][column]; // fails: RowBelow RowAbove ColumnBelow ColumnAbove
Letter(i) return gText[i]; // fails: TextAbove
One(i) return gOne[i]; // fails: OneAbove
Score(playerid) return gScore[playerid]; // fails: NoPlayer
Divide(a, b) return a / b; // fails: DivideByZero
Remainder(a, b) return a % b; // fails: RemainderOfZero
Forever(n) return Forever(n + 1) + 1; // fails: EndlessRecursion
Fifth(i, const name[]) { gSink += name[0]; return gList[i]; } // fails: FiveDeep
Fourth(i) return Fifth(i + 1, "Bob") + 1;
Third(i, Float:part) return Fourth(i + 1) + floatround(part);
Second(i) return Third(i + 1, 1.5) + 1;
First(i) return Second(i + 1) + 1;

// Not a mistake: the first and the last element
forward BothEnds();
public BothEnds()
{
	for (new i; i < 2; i++)
	{
		WriteAt(0, 1); WriteAt(9, 2);
		gSink += ReadAt(0) + ReadAt(9) + Local(0) + Local(4) + Grid(0, 0) + Grid(2, 3) + Letter(0) + Letter(15) + One(0) + Score(0) + Score(MAX_PLAYERS - 1);
	}
	print("BothEnds is fine");
}
forward ReadBelow(); public ReadBelow() { ReadAt(-1); print("not reached"); }
forward ReadAbove(); public ReadAbove() { ReadAt(10); print("not reached"); }
forward ReadFarBelow(); public ReadFarBelow() { ReadAt(cellmin); print("not reached"); }
forward ReadFarAbove(); public ReadFarAbove() { ReadAt(cellmax); print("not reached"); }
forward WriteBelow(); public WriteBelow() { WriteAt(-1, 5); print("not reached"); }
forward WriteAbove(); public WriteAbove() { WriteAt(10, 5); print("not reached"); }
forward LocalBelow(); public LocalBelow() { Local(-1); print("not reached"); }
forward LocalAbove(); public LocalAbove() { Local(5); print("not reached"); }
forward RowBelow(); public RowBelow() { Grid(-1, 0); print("not reached"); }
forward RowAbove(); public RowAbove() { Grid(3, 0); print("not reached"); }
forward ColumnBelow(); public ColumnBelow() { Grid(1, -1); print("not reached"); }
forward ColumnAbove(); public ColumnAbove() { Grid(1, 4); print("not reached"); }
forward TextAbove(); public TextAbove() { Letter(16); print("not reached"); }
forward OneAbove(); public OneAbove() { One(1); print("not reached"); }
forward NoPlayer(); public NoPlayer() { Score(INVALID_PLAYER_ID); print("not reached"); }
forward LoopTooFar();
public LoopTooFar()
{
	for (new i; i <= sizeof gList; i++) gList[i] = i; // fails: LoopTooFar
	print("not reached");
}
forward DivideByZero(); public DivideByZero() { Divide(7, gZero); print("not reached"); }
forward RemainderOfZero(); public RemainderOfZero() { Remainder(7, gZero); print("not reached"); }
forward EndlessRecursion(); public EndlessRecursion() { Forever(1); print("not reached"); }
forward FiveDeep(); public FiveDeep() { First(6); print("not reached"); }
// The error only ends the inner callback, the outer one goes on
forward InsideCall(); public InsideCall() { ReadAt(11); print("not reached"); }
forward OuterCall(); public OuterCall() { CallLocalFunction("InsideCall", ""); print("OuterCall goes on"); }
forward InsideRemote(); public InsideRemote() { ReadAt(12); print("not reached"); }
forward OuterRemote(); public OuterRemote() { CallRemoteFunction("InsideRemote", ""); print("OuterRemote goes on"); }
forward TwoCallsDeep(); public TwoCallsDeep() { ReadAt(13); print("not reached"); }
forward MiddleCall(); public MiddleCall() { CallLocalFunction("TwoCallsDeep", ""); print("MiddleCall goes on"); }
forward TopCall(); public TopCall() { CallLocalFunction("MiddleCall", ""); print("TopCall goes on"); }

forward Done();
public Done() { print("MISTAKES done"); }

main() {}

public OnGameModeInit()
{
	static const callbacks[][] = {
		"BothEnds", "ReadBelow", "ReadAbove", "ReadFarBelow", "ReadFarAbove", "WriteBelow", "WriteAbove", "LocalBelow", "LocalAbove", "RowBelow",
		"RowAbove", "ColumnBelow", "ColumnAbove", "TextAbove", "OneAbove", "NoPlayer", "LoopTooFar", "DivideByZero", "RemainderOfZero",
		"EndlessRecursion", "FiveDeep", "OuterCall", "OuterRemote", "TopCall", "BothEnds", "Done"
	};
	for (new i; i < sizeof callbacks; i++) SetTimer(callbacks[i], 100 + i * 40, false);
	print("MISTAKES start");
	gList[gZero - 1] = 1; // fails: OnGameModeInit
	print("not reached");
	return 1;
}
