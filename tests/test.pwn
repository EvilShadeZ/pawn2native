// Test script for the AMX -> C++ translator. Self-contained: no includes.
// Lines starting with "TIME" are timings, everything else must match exactly.
#pragma rational Float

native print(const text[]);
native printf(const format[], {Float, _}:...);
native GetTickCount();
native CallLocalFunction(const name[], const specifiers[], {Float, _}:...);
native numargs();
native getarg(arg, index = 0);
native Float:float(value);
native Float:floatadd(Float:a, Float:b);
native Float:floatmul(Float:a, Float:b);
native Float:floatdiv(Float:a, Float:b);
native Float:operator+(Float:a, Float:b) = floatadd;
native Float:operator*(Float:a, Float:b) = floatmul;
native Float:operator/(Float:a, Float:b) = floatdiv;

#define SIEVE 100000

new gSieve[SIEVE + 1];
new gGrid[8][16];
new const gNames[4][8] = {"zero", "one", "two", "three"};
new gCounter;

forward OnTestEvent(a, b);
forward OnTestString(const s[], n);

public OnTestEvent(a, b)
{
	gCounter += a;
	return a * b;
}

public OnTestString(const s[], n)
{
	printf("  public got '%s' and %d", s, n);
	return strLen(s) + n;
}

strLen(const s[])
{
	new i;
	while (s[i]) i++;
	return i;
}

reverse(s[])
{
	for (new a = 0, b = strLen(s) - 1; a < b; a++, b--)
	{
		new t = s[a];
		s[a] = s[b];
		s[b] = t;
	}
}

fib(n)
	return n < 2 ? n : fib(n - 1) + fib(n - 2);

sum(...)
{
	new total;
	for (new i = 0, n = numargs(); i < n; i++) total += getarg(i);
	return total;
}

minMax(const arr[], size, &lo, &hi)
{
	lo = hi = arr[0];
	for (new i = 1; i < size; i++)
	{
		if (arr[i] < lo) lo = arr[i];
		if (arr[i] > hi) hi = arr[i];
	}
}

classify(n)
{
	switch (n)
	{
		case 0: return 10;
		case 1, 2: return 20;
		case 5..8: return 30;
		case -3: return 40;
	}
	return 99;
}

copyName(idx)
{
	new out[8];
	out = gNames[idx];
	return out;
}

sieve()
{
	new count;
	for (new i = 2; i <= SIEVE; i++) gSieve[i] = 1;
	for (new i = 2; i * i <= SIEVE; i++)
	{
		if (!gSieve[i]) continue;
		for (new j = i * i; j <= SIEVE; j += i) gSieve[j] = 0;
	}
	for (new i = 2; i <= SIEVE; i++) count += gSieve[i];
	return count;
}

sortTest()
{
	new a[400], seed = 12345, h;
	for (new i = 0; i < sizeof a; i++)
	{
		seed = seed * 1103515245 + 12345;
		a[i] = (seed >>> 16) & 0x7FFF;
	}
	for (new i = 0; i < sizeof a - 1; i++)
		for (new j = 0; j < sizeof a - 1 - i; j++)
			if (a[j] > a[j + 1])
			{
				new t = a[j];
				a[j] = a[j + 1];
				a[j + 1] = t;
			}
	for (new i = 0; i < sizeof a; i++) h = h * 31 + a[i];
	return h;
}

Float:floatLoop(n)
{
	new Float:x = 1.0;
	for (new i = 0; i < n; i++) x = x * 0.999 + float(i & 7) / 3.0;
	return x;
}

correctness()
{
	print("hello from pawn");
	printf("fib(20)=%d primes=%d sort=%d", fib(20), sieve(), sortTest());
	printf("div %d %d %d %d", -7 / 2, -7 % 2, 7 / -2, 7 % -2);
	new seven = -7, two = 2;
	printf("div2 %d %d %d %d", seven / two, seven % two, seven >> 1, seven >>> 28);
	printf("sum %d hex %x char %c", sum(1, 2, 3, 40), 0xBEEF, 'Q');

	for (new i = 0; i < sizeof gGrid; i++)
		for (new j = 0; j < sizeof gGrid[]; j++) gGrid[i][j] = i * j - 3;
	new lo, hi;
	minMax(gGrid[7], sizeof gGrid[], lo, hi);
	printf("grid %d %d %d", gGrid[7][15], lo, hi);

	new line[32] = "translate me";
	reverse(line);
	printf("rev '%s' len %d name %s", line, strLen(line), copyName(3));

	for (new i = -4; i < 10; i += 1) printf("classify %d = %d", i, classify(i));

	printf("float %.4f bits %x", floatLoop(1000), _:floatLoop(1000));
	for (new i = 0, h = 0; i < 2000; i++)
	{
		h = h * 31 + _:floatLoop(i);
		if (i == 1999) printf("float hash of 2000 results %x", h);
	}
	printf("callA %d", CallLocalFunction("OnTestEvent", "dd", 6, 7));
	printf("callB %d", CallLocalFunction("OnTestString", "sd", "abc", 4));
	printf("callC %d counter %d", CallLocalFunction("NoSuchPublic", ""), gCounter);
}

timings()
{
	new t, r;

	t = GetTickCount();
	r = fib(35);
	printf("TIME fib(35) recursion: %d ms (%d)", GetTickCount() - t, r);

	t = GetTickCount();
	for (new i = 0; i < 300; i++) r = sieve();
	printf("TIME sieve array loops: %d ms (%d)", GetTickCount() - t, r);

	t = GetTickCount();
	for (new i = 0; i < 300; i++) r = sortTest();
	printf("TIME bubble sort: %d ms (%d)", GetTickCount() - t, r);

	t = GetTickCount();
	new Float:f = floatLoop(10000000);
	printf("TIME float natives: %d ms (%.4f)", GetTickCount() - t, f);

	t = GetTickCount();
	for (new i = 0; i < 1000000; i++) r = CallLocalFunction("OnTestEvent", "dd", i, 2);
	printf("TIME CallLocalFunction x1M: %d ms (%d)", GetTickCount() - t, r);
}

// Last test: an out-of-range index must stop the script, not corrupt memory.
crash(idx)
{
	print("before bad index");
	gGrid[2][idx] = 1;
	print("NOT REACHED");
}

main()
{
	correctness();
	timings();
	crash(16);
	print("NOT REACHED EITHER");
}

// sscanf adds this one. It must not be taken for YSI, which can't be embedded.
forward @CO_SSCANF();
public @CO_SSCANF() return 1;
