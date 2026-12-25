// Speed of typical script code. Prints nanoseconds per round: the best of three runs of at least 150 ms each.
#include <open.mp>
#pragma warning disable 217 // indentation: the RUN lines expand to blocks

const PLAYERS = 100;
const POINTS = 200;
new Float:gPlayer[PLAYERS][3], Float:gPoint[POINTS][3], gNumbers[500], gSieve[5000], gText[128];
new gSink;

fib(n) return n < 2 ? n : fib(n - 1) + fib(n - 2);

// Plain integer maths: 10,000 loop rounds, each a multiply, add, shift and xor.
Loops()
{
	new x = 1;
	for (new i = 1; i < 10000; i++) x = (x * 31 + i) ^ (x >>> 7);
	gSink += x;
}
// Global array access: finds the prime numbers below 5,000.
Sieve()
{
	for (new i; i < sizeof gSieve; i++) gSieve[i] = 1;
	for (new i = 2; i * i < sizeof gSieve; i++)
		if (gSieve[i]) for (new j = i * i; j < sizeof gSieve; j += i) gSieve[j] = 0;
	gSink += gSieve[4999];
}
// Script functions calling each other: fib(18) makes 8,361 calls to a tiny function.
Calls() gSink += fib(18);
// Array reads, writes and comparisons: insertion sort of 500 random numbers.
Sort()
{
	new seed = 12345;
	for (new i; i < sizeof gNumbers; i++) gNumbers[i] = (seed = seed * 1103515245 + 12345) >>> 16;
	for (new i = 1; i < sizeof gNumbers; i++)
	{
		new v = gNumbers[i], j = i - 1;
		while (j >= 0 && gNumbers[j] > v) { gNumbers[j + 1] = gNumbers[j]; j--; }
		gNumbers[j + 1] = v;
	}
	gSink += gNumbers[250];
}
// "Which of 200 places is each of 100 players near?" 20,000 checks with 3D float maths on global arrays.
// No streamer or player natives: the positions are already in the script.
Distances()
{
	for (new p; p < PLAYERS; p++)
		for (new i; i < POINTS; i++)
		{
			new Float:x = gPlayer[p][0] - gPoint[i][0], Float:y = gPlayer[p][1] - gPoint[i][1], Float:z = gPlayer[p][2] - gPoint[i][2];
			if (x * x + y * y + z * z < 400.0) gSink++;
		}
}
// The same checks with the real distance, which needs a square root each time.
RealDistances()
{
	for (new p; p < PLAYERS; p++)
		for (new i; i < POINTS; i++)
		{
			new Float:x = gPlayer[p][0] - gPoint[i][0], Float:y = gPlayer[p][1] - gPoint[i][1], Float:z = gPlayer[p][2] - gPoint[i][2];
			if (floatsqroot(x * x + y * y + z * z) < 20.0) gSink++;
		}
}
// The prices of 1,000 items with 15% off, rounded to whole dollars.
Prices() for (new i; i < 1000; i++) gSink += floatround(float(100 + i * 7) * 0.85);
// Goes through a 60 letter sentence, makes it upper case and removes the spaces.
Text()
{
	new source[] = "The quick brown fox jumps over the lazy dog, again and again", n;
	for (new i; source[i]; i++)
	{
		new c = source[i];
		if ('a' <= c <= 'z') c -= 32;
		if (c != ' ') gText[n++] = c;
	}
	gText[n] = 0;
	gSink += n;
}
// 2,000 calls to small natives. The slots are empty, so this is mostly the cost of the call itself.
Natives() for (new i; i < 1000; i++) gSink += _:IsPlayerConnected(i % 100) + _:GetPlayerState(i % 100);
// 100 calls to format() with a string, a number and a float. The server does the work.
Formatting() for (new i; i < 100; i++) format(gText, sizeof gText, "%s has %d points and %.2f health", "Player", i, 99.5), gSink += gText[0];

// 1,000 calls from the server into a callback, through CallLocalFunction.
forward Empty(value);
public Empty(value) return value;
Callbacks() for (new i; i < 1000; i++) gSink += CallLocalFunction("Empty", "i", i);

// The same, with a callback that does a little: a loop over 10 array cells.
new gList[50];
forward Small(value);
public Small(value) { new sum; for (new i; i < 10; i++) sum += gList[(value + i) % 50]; return sum; }
SmallCallbacks() for (new i; i < 1000; i++) gSink += CallLocalFunction("Small", "i", i);

#define RUN(%0) { new best = cellmax; for (new t; t < 3; t++) { new n, s = GetTickCount(), e; do { for (new k; k < 20; k++) %0(); n += 20; e = GetTickCount() - s; } while (e < 150); new ns = floatround(float(e) * 1000000.0 / float(n)); if (ns < best) best = ns; } printf("BENCH %s %d", #%0, best); }

main() {}
public OnGameModeInit() return SetTimer("Measure", 200, false); // not while the server starts: compiled callbacks only start directly after that
forward Measure();
public Measure()
{
	for (new i; i < PLAYERS; i++) for (new k; k < 3; k++) gPlayer[i][k] = float((i * 7919 + k * 104729) % 3000);
	for (new i; i < POINTS; i++) for (new k; k < 3; k++) gPoint[i][k] = float((i * 6101 + k * 15485) % 3000);
	RUN(Loops)
	RUN(Sieve)
	RUN(Calls)
	RUN(Sort)
	RUN(Distances)
	RUN(RealDistances)
	RUN(Prices)
	RUN(Text)
	RUN(Natives)
	RUN(Formatting)
	RUN(Callbacks)
	RUN(SmallCallbacks)
	printf("BENCH done %d", gSink != 0);
}
