// Shared by the YSI tests. YSI changes the script while it starts, and compiled code takes over after that, so every
// test runs twice: round 1 in main() is always Pawn, round 2 is compiled when there is a compiled version.
// Each check has its answer written next to it, so a mistake in YSI itself can't pass as correct.
forward RunTests();
forward FinishTests();
forward NextRound();
forward EndRound();

new gWrong, gChecks;

stock Check(const name[], got, want)
{
	gChecks++;
	if (got == want) return printf("%s: %d", name, got);
	gWrong++;
	return printf("%s: %d WRONG, should be %d", name, got, want);
}

stock CheckText(const name[], const got[], const want[])
{
	gChecks++;
	if (!strcmp(got, want) && strlen(got) == strlen(want)) return printf("%s: %s", name, got);
	gWrong++;
	return printf("%s: %s WRONG, should be %s", name, got, want);
}

main()
{
	print("ysi round 1");
	RunTests();
	SetTimer("NextRound", 1500, false);
}

public NextRound()
{
	FinishTests();
	print("ysi round 2");
	RunTests();
	SetTimer("EndRound", 1500, false);
}

public EndRound()
{
	FinishTests();
	printf("ysi end, %d checks, %d wrong", gChecks, gWrong);
}
