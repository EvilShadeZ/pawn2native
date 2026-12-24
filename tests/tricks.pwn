// Things that are easy to translate wrongly. No includes.
#pragma rational Float
native printf(const format[], {Float, _}:...);
native print(const text[]);
native Float:floatdiv(Float:a, Float:b);
native Float:floatadd(Float:a, Float:b);
native Float:floatsub(Float:a, Float:b);
native Float:floatmul(Float:a, Float:b);
native floatcmp(Float:a, Float:b);
native Float:float(value);

new gGuard = 1234;

// Reads and changes an argument of the function that called it, like some string libraries do.
callerArg(n)
{
	new value;
	#emit LOAD.S.pri 0
	#emit ADD.C 12
	#emit LOAD.S.alt n
	#emit SHL.C.alt 2
	#emit ADD
	#emit MOVE.alt
	#emit LOAD.I
	#emit STOR.S.pri value
	#emit CONST.pri 77
	#emit STOR.I
	return value;
}
usesCaller(a, b)
{
	new r = callerArg(1);
	printf("caller arg %d, now a=%d b=%d", r, a, b);
}
heapTrick(size)
{
	new before, after;
	#emit LCTRL 2
	#emit STOR.S.pri before
	#emit LOAD.S.alt size
	#emit ADD
	#emit SCTRL 2
	#emit LCTRL 2
	#emit STOR.S.pri after
	#emit LOAD.S.pri before
	#emit SCTRL 2
	return after - before;
}
floats()
{
	new Float:zero = 0.0, Float:nan = floatdiv(zero, zero), Float:inf = floatdiv(1.0, zero);
	printf("cmp %d %d %d", floatcmp(1.5, 1.5), floatcmp(2.0, 1.0), floatcmp(-2.0, 1.0));
	printf("nan %d %d %d inf %d %d", floatcmp(nan, 1.0), floatcmp(1.0, nan), floatcmp(nan, nan), floatcmp(inf, 1.0), floatcmp(1.0, inf));
	printf("zero %d", floatcmp(floatmul(-1.0, zero), zero));
	new h;
	for (new i = -3000; i < 3000; i++)
	{
		new Float:f = float(i * 7919);
		h = h * 31 + _:floatdiv(floatsub(floatmul(f, 1.1), 0.37), floatadd(f, 0.013)) + floatcmp(f, 100.5);
	}
	printf("hash %x", h);
}
edge(n)
{
	new low = cellmin, m = -1;
	printf("min %d %d %d", low / n, low % n, (low + n) * m);
	printf("shift %d %d %d", low >> 31, low >>> 31, n << 33);
}
naps()
{
	print("before sleep");
	sleep 30;
	print("after sleep");
}
main()
{
	print("tricks start");
	usesCaller(5, 6);
	printf("heap %d", heapTrick(64));
	floats();
	edge(3);
	printf("guard %d", gGuard);
	naps(); // main pauses, so it stays in Pawn and everything above is called from there
	print("tricks end");
}
