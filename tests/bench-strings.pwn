// Speed of the natives that are built in without --slow-strings. Prints nanoseconds per round of 1,000 calls: the best of three runs of
// at least 100 ms each. "Nothing" is the same loop without a native, so the rest of a round is the native itself.
#include <open.mp>
#pragma warning disable 217 // indentation: the RUN lines expand to blocks

const N = 1000;
new gSink, gCommand[] = "/vehicle", gName[] = "Some_Player", gSame[] = "Some_Player";
new gLine[] = "The quick brown fox jumps over the lazy dog and runs away from it, as far as it can";
new gPacked[] = !"The quick brown fox jumps over the lazy dog and runs away from it, as far as it can";
new gPacked2[] = !"The quick brown fox jumps over the lazy dog and runs away from it, as far as it could";
new gLine2[] = "The quick brown fox jumps over the lazy dog and runs away from it, as far as it could";

Nothing() { for (new i; i < N; i++) gSink += gLine[i & 7]; }
OtherCommand() { for (new i; i < N; i++) gSink += strcmp(gCommand, "/help"); }
SameName() { for (new i; i < N; i++) gSink += strcmp(gName, gSame); }
SameNameNoCase() { for (new i; i < N; i++) gSink += strcmp(gName, gSame, true); }
LongLines() { for (new i; i < N; i++) gSink += strcmp(gLine, gLine2); }
FindWord() { for (new i; i < N; i++) gSink += strfind(gLine, "lazy"); }
FindWordNoCase() { for (new i; i < N; i++) gSink += strfind(gLine, "LAZY", true); }
FindPacked() { for (new i; i < N; i++) gSink += strfind(gPacked, "lazy"); }
ComparePacked() { for (new i; i < N; i++) gSink += strcmp(gPacked, gPacked2); }
LengthPacked() { for (new i; i < N; i++) gSink += strlen(gPacked); }
LengthName() { for (new i; i < N; i++) gSink += strlen(gName); }
LengthLine() { for (new i; i < N; i++) gSink += strlen(gLine); }

#define RUN(%0) { new best = cellmax; for (new t; t < 3; t++) { new n, s = GetTickCount(), e; do { for (new k; k < 20; k++) %0(); n += 20; e = GetTickCount() - s; } while (e < 100); new ns = floatround(float(e) * 1000000.0 / float(n)); if (ns < best) best = ns; } printf("BENCH %s %d", #%0, best); }

main() {}
public OnGameModeInit()
{
	RUN(Nothing) RUN(OtherCommand) RUN(SameName) RUN(SameNameNoCase) RUN(LongLines) RUN(FindWord) RUN(FindWordNoCase) RUN(FindPacked) RUN(ComparePacked) RUN(LengthPacked) RUN(LengthName) RUN(LengthLine)
	printf("BENCH done %d", gSink & 1);
	return 1;
}
