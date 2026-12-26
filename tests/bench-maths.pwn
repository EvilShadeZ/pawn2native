// Speed of the maths natives that are built in without --slow-maths. Prints nanoseconds per round of 1,000 calls: the best of three runs of
// at least 100 ms each. "Nothing" is the same loop without a native, so the rest of a round is the native itself.
#include <open.mp>
#pragma warning disable 217 // indentation: the RUN lines expand to blocks

const N = 1000;
new Float:gValue[N], Float:gSmall[N], gNumber[N], gSink; // 0 to 360, -1 to 1, 0 to 99

Nothing() { new Float:s; for (new i; i < N; i++) s += gValue[i]; gSink += _:s; }
Sqroot() { new Float:s; for (new i; i < N; i++) s += floatsqroot(gValue[i]); gSink += _:s; }
Abs() { new Float:s; for (new i; i < N; i++) s += floatabs(gSmall[i]); gSink += _:s; }
Sin() { new Float:s; for (new i; i < N; i++) s += floatsin(gValue[i], degrees); gSink += _:s; }
Cos() { new Float:s; for (new i; i < N; i++) s += floatcos(gValue[i], degrees); gSink += _:s; }
Tan() { new Float:s; for (new i; i < N; i++) s += floattan(gValue[i], degrees); gSink += _:s; }
Asin() { new Float:s; for (new i; i < N; i++) s += asin(gSmall[i]); gSink += _:s; }
Acos() { new Float:s; for (new i; i < N; i++) s += acos(gSmall[i]); gSink += _:s; }
Atan() { new Float:s; for (new i; i < N; i++) s += atan(gSmall[i]); gSink += _:s; }
Atan2() { new Float:s; for (new i; i < N; i++) s += atan2(gSmall[i], gValue[i]); gSink += _:s; }
Fract() { new Float:s; for (new i; i < N; i++) s += floatfract(gValue[i]); gSink += _:s; }
Power() { new Float:s; for (new i; i < N; i++) s += floatpower(gValue[i], 1.7); gSink += _:s; }
Log() { new Float:s; for (new i; i < N; i++) s += floatlog(gValue[i] + 1.0); gSink += _:s; }

NothingInt() { new s; for (new i; i < N; i++) s += gNumber[i]; gSink += s; }
Round() { new s; for (new i; i < N; i++) s += floatround(gValue[i]); gSink += s; }
Floor() { new s; for (new i; i < N; i++) s += floatround(gValue[i], floatround_floor); gSink += s; }
Ceil() { new s; for (new i; i < N; i++) s += floatround(gValue[i], floatround_ceil); gSink += s; }
ToZero() { new s; for (new i; i < N; i++) s += floatround(gValue[i], floatround_tozero); gSink += s; }
Min() { new s; for (new i; i < N; i++) s += min(gNumber[i], 50); gSink += s; }
Max() { new s; for (new i; i < N; i++) s += max(gNumber[i], 50); gSink += s; }
Clamp() { new s; for (new i; i < N; i++) s += clamp(gNumber[i], 20, 70); gSink += s; }

#define RUN(%0) { new best = cellmax; for (new t; t < 3; t++) { new n, s = GetTickCount(), e; do { for (new k; k < 20; k++) %0(); n += 20; e = GetTickCount() - s; } while (e < 100); new ns = floatround(float(e) * 1000000.0 / float(n)); if (ns < best) best = ns; } printf("BENCH %s %d", #%0, best); }

main() {}
public OnGameModeInit()
{
	for (new i; i < N; i++)
	{
		gValue[i] = float(i * 7919 % 3600) / 10.0;
		gSmall[i] = float(i * 7919 % 2001 - 1000) / 1000.0;
		gNumber[i] = i * 7919 % 100;
	}
	RUN(Nothing)
	RUN(Sqroot)
	RUN(Abs)
	RUN(Sin)
	RUN(Cos)
	RUN(Tan)
	RUN(Asin)
	RUN(Acos)
	RUN(Atan)
	RUN(Atan2)
	RUN(Fract) RUN(Power) RUN(Log)
	RUN(NothingInt)
	RUN(Round)
	RUN(Floor)
	RUN(Ceil)
	RUN(ToZero)
	RUN(Min)
	RUN(Max)
	RUN(Clamp)
	printf("BENCH done %d", gSink != 0);
	return 1;
}
