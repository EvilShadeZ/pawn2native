// Heavy work: every test runs once and prints its answer and how long it took. The server stands still meanwhile.
// Needs no players, plugins or files. Plain Pawn needs a few minutes for all of it.
#include <open.mp>
#pragma dynamic 65536

// How many prime numbers are there up to 2,147,483,647, the largest number a Pawn variable can hold? (105,097,565)
// A sieve in blocks: all of it at once would need 4 GB. Only odd numbers are looked at.
const LIMIT = cellmax;
const ROOT = 46340; // the square root of LIMIT
const BLOCK = 32768;
new gSmall[ROOT + 1], gPrimes[5000], gNext[5000], gBlock[BLOCK];
Primes()
{
	new primes, count = 1, last = 2; // 2 is the only even one
	for (new i = 3; i <= ROOT; i += 2)
	{
		if (gSmall[i]) continue;
		gPrimes[primes] = i;
		gNext[primes++] = i * i / 2; // the number n is at place n / 2
		if (i <= ROOT / i) for (new j = i * i; j <= ROOT; j += i) gSmall[j] = 1;
	}
	for (new start; start <= LIMIT / 2; start += BLOCK)
	{
		for (new i; i < BLOCK; i++) gBlock[i] = 1;
		if (start == 0) gBlock[0] = 0; // 1 is not a prime number
		for (new p; p < primes; p++)
		{
			new step = gPrimes[p], j = gNext[p] - start;
			if (j >= BLOCK) continue;
			for (; j < BLOCK; j += step) gBlock[j] = 0;
			gNext[p] = start + j;
		}
		for (new i; i < BLOCK; i++) if (gBlock[i]) { count++; last = (start + i) * 2 + 1; }
	}
	printf("RESULT Primes %d, the last one is %d", count, last);
}

// The sun and four planets pull on each other for 1,000,000 steps.
enum E_BODY { Float:E_X, Float:E_Y, Float:E_Z, Float:E_VX, Float:E_VY, Float:E_VZ, Float:E_MASS };
new gBodies[5][E_BODY] = {
	{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.478418},
	{4.841431, -1.160320, -0.103622, 0.606326, 2.811987, -0.025218, 0.037694},
	{8.343367, 4.124799, -0.403523, -1.010774, 1.825662, 0.008416, 0.011286},
	{12.894369, -15.111151, -0.223308, 1.082791, 0.868713, -0.010833, 0.001724},
	{15.379697, -25.919314, 0.179259, 0.979091, 0.594699, -0.034756, 0.002034}
};
Planets()
{
	for (new step; step < 1000000; step++)
	{
		for (new a; a < 5; a++) for (new b = a + 1; b < 5; b++)
		{
			new Float:x = gBodies[a][E_X] - gBodies[b][E_X], Float:y = gBodies[a][E_Y] - gBodies[b][E_Y], Float:z = gBodies[a][E_Z] - gBodies[b][E_Z];
			new Float:square = x * x + y * y + z * z, Float:pull = 0.001 / (square * floatsqroot(square));
			new Float:ma = gBodies[a][E_MASS] * pull, Float:mb = gBodies[b][E_MASS] * pull;
			gBodies[a][E_VX] -= x * mb; gBodies[a][E_VY] -= y * mb; gBodies[a][E_VZ] -= z * mb;
			gBodies[b][E_VX] += x * ma; gBodies[b][E_VY] += y * ma; gBodies[b][E_VZ] += z * ma;
		}
		for (new a; a < 5; a++)
		{
			gBodies[a][E_X] += 0.001 * gBodies[a][E_VX]; gBodies[a][E_Y] += 0.001 * gBodies[a][E_VY]; gBodies[a][E_Z] += 0.001 * gBodies[a][E_VZ];
		}
	}
	// the exact bits of the floats, so that the smallest difference shows
	for (new a; a < 5; a++) printf("RESULT Planets %d: %08x %08x %08x", a, _:gBodies[a][E_X], _:gBodies[a][E_Y], _:gBodies[a][E_Z]);
}

// The Mandelbrot picture, 800 x 800 points with up to 1,000 rounds each.
Mandelbrot()
{
	new inside, rounds;
	for (new py; py < 800; py++) for (new px; px < 800; px++)
	{
		new Float:cx = float(px) / 800.0 * 3.0 - 2.0, Float:cy = float(py) / 800.0 * 3.0 - 1.5, Float:x = 0.0, Float:y = 0.0, n;
		for (; n < 1000; n++)
		{
			new Float:xx = x * x, Float:yy = y * y;
			if (xx + yy > 4.0) break;
			y = 2.0 * x * y + cy;
			x = xx - yy + cx;
		}
		rounds += n;
		if (n == 1000) inside++;
	}
	printf("RESULT Mandelbrot %d points inside, %d rounds", inside, rounds);
}

// Multiplies two tables of 400 x 400 floats.
const SIZE = 400;
new Float:gA[SIZE][SIZE], Float:gB[SIZE][SIZE], Float:gC[SIZE][SIZE];
Matrix()
{
	for (new i; i < SIZE; i++) for (new j; j < SIZE; j++) gA[i][j] = float((i * 7 + j * 13) % 100) / 10.0, gB[i][j] = float((i * 11 + j * 3) % 100) / 10.0;
	for (new i; i < SIZE; i++) for (new j; j < SIZE; j++)
	{
		new Float:sum = 0.0;
		for (new k; k < SIZE; k++) sum += gA[i][k] * gB[k][j];
		gC[i][j] = sum;
	}
	new check;
	for (new i; i < SIZE; i++) for (new j; j < SIZE; j++) check = check * 31 + _:gC[i][j];
	printf("RESULT Matrix %08x", check);
}

// SHA-256 of 16 MB, the letter "a" 16,777,216 times.
new const K[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};
#define ROTATE(%0,%1) ((%0) >>> (%1) | (%0) << (32 - (%1)))
new gHash[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}, gWords[64];
HashBlock()
{
	for (new i = 16; i < 64; i++)
	{
		new a = gWords[i - 15], b = gWords[i - 2];
		gWords[i] = gWords[i - 16] + (ROTATE(a, 7) ^ ROTATE(a, 18) ^ a >>> 3) + gWords[i - 7] + (ROTATE(b, 17) ^ ROTATE(b, 19) ^ b >>> 10);
	}
	new a = gHash[0], b = gHash[1], c = gHash[2], d = gHash[3], e = gHash[4], f = gHash[5], g = gHash[6], h = gHash[7];
	for (new i; i < 64; i++)
	{
		new t = h + (ROTATE(e, 6) ^ ROTATE(e, 11) ^ ROTATE(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + gWords[i];
		new u = (ROTATE(a, 2) ^ ROTATE(a, 13) ^ ROTATE(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
		h = g; g = f; f = e; e = d + t; d = c; c = b; b = a; a = t + u;
	}
	gHash[0] += a; gHash[1] += b; gHash[2] += c; gHash[3] += d; gHash[4] += e; gHash[5] += f; gHash[6] += g; gHash[7] += h;
}
Sha256()
{
	const BYTES = 16777216;
	for (new block; block < BYTES / 64; block++)
	{
		for (new i; i < 16; i++) gWords[i] = 0x61616161;
		HashBlock();
	}
	for (new i; i < 16; i++) gWords[i] = 0;
	gWords[0] = 0x80000000; gWords[15] = BYTES * 8; // the end: a one, and the length in bits
	HashBlock();
	printf("RESULT Sha256 %08x%08x%08x%08x%08x%08x%08x%08x", gHash[0], gHash[1], gHash[2], gHash[3], gHash[4], gHash[5], gHash[6], gHash[7]);
}

// In how many ways can 14 queens stand on a 14 x 14 chess board without attacking each other? (365,596)
new gColumn[14], gUp[27], gDown[27];
Place(row)
{
	if (row == 14) return 1;
	new ways;
	for (new i; i < 14; i++)
	{
		if (gColumn[i] || gUp[row + i] || gDown[row - i + 13]) continue;
		gColumn[i] = gUp[row + i] = gDown[row - i + 13] = 1;
		ways += Place(row + 1);
		gColumn[i] = gUp[row + i] = gDown[row - i + 13] = 0;
	}
	return ways;
}
Queens() printf("RESULT Queens %d", Place(0));

// Quicksort of 5,000,000 random numbers.
const NUMBERS = 5000000;
new gNumbers[NUMBERS];
SortPart(low, high)
{
	while (low < high)
	{
		new i = low, j = high, middle = gNumbers[low + (high - low) / 2];
		while (i <= j)
		{
			while (gNumbers[i] < middle) i++;
			while (gNumbers[j] > middle) j--;
			if (i <= j) { new swap = gNumbers[i]; gNumbers[i++] = gNumbers[j]; gNumbers[j--] = swap; }
		}
		// the shorter side in a call of its own, the longer one in this loop
		if (j - low < high - i) { SortPart(low, j); low = i; }
		else { SortPart(i, high); high = j; }
	}
}
Quicksort()
{
	new seed = 12345, wrong, check;
	for (new i; i < NUMBERS; i++) gNumbers[i] = (seed = seed * 1103515245 + 12345) >>> 1;
	SortPart(0, NUMBERS - 1);
	for (new i = 1; i < NUMBERS; i++) { if (gNumbers[i - 1] > gNumbers[i]) wrong++; check = check * 31 + gNumbers[i]; }
	printf("RESULT Quicksort %d in the wrong order, %08x", wrong, check);
}

#define RUN(%0) time = GetTickCount(); %0(); printf("BENCH %s %d", #%0, GetTickCount() - time);

main() {}
public OnGameModeInit() return SetTimer("Measure", 200, false);
forward Measure();
public Measure()
{
	new time;
	RUN(Primes)
	RUN(Planets)
	RUN(Mandelbrot)
	RUN(Matrix)
	RUN(Sha256)
	RUN(Queens)
	RUN(Quicksort)
	print("BENCH done");
}
