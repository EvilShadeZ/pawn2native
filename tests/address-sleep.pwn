// A function that is called by its address pauses the script. No includes.
native printf(const format[], {Float, _}:...);
native print(const text[]);

nap(a, b)
{
	new local = a * 2;
	printf("nap %d %d", a, b);
	sleep 20;
	printf("awake %d %d", a, local);
	return local + b;
}
byAddress(a, b)
{
	new before = a + 1, result;
	#emit PUSH.S b
	#emit PUSH.S a
	#emit PUSH.C 8
	#emit LCTRL 6
	#emit ADD.C 28
	#emit PUSH.pri
	#emit CONST.pri nap
	#emit SCTRL 6
	#emit STOR.S.pri result
	printf("back %d %d", before, result);
	return result;
}
// Compiled code needs some room in a function that doesn't pause.
hash(n)
{
	new h = 7, small[8];
	for (new i = 0; i < n; i++)
	{
		small[i % sizeof small] += i;
		h = h * 31 + small[(i * 3) % sizeof small];
		if (h & 1) h ^= n; else h += i;
		if (h > 100000) h %= 1000;
	}
	for (new i = 0; i < sizeof small; i++) h += small[i] * i;
	return h;
}
main()
{
	print("sleep start");
	printf("hash %d", hash(100));
	if (byAddress(1, 2) == 12345) nap(0, 0);
	new sum;
	for (new i = 0; i < 4; i++) sum += byAddress(i, sum);
	printf("sum %d", sum);
	print("sleep end");
}
