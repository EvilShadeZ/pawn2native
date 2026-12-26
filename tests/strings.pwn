// The natives that are built in without --slow-strings. Every result goes into a checksum per native, and some are also printed.
native printf(const format[], {Float, _}:...);
native print(const text[]);
native strlen(const text[]);
native strcmp(const a[], const b[], ignorecase = 0, length = cellmax);
native strfind(const text[], const sub[], ignorecase = 0, start = 0);
native strpack(dest[], const source[], size = sizeof dest);
native lengthAt(address) = strlen; // any number as the address
native compareAt(address, const b[], ignorecase, length) = strcmp;
native findAt(address, const sub[], ignorecase, start) = strfind;

new const Letters[] = { 'a', 'A', 'b', 'B', 'z', 'Z', '@', '[', '`', '{', 'a', 'a', 'b', 'a', 'b', 'A' };
new const Odd[] = { 1, 127, 128, 196, 223, 228, 255, 256, 0x10FFFF, 0xFFFFFF, 0x1000000, cellmin, -1, 'A' - 256 };
new gSeed = 1, gLength, gCompare, gFind, gOdd;
new gA[70], gB[70], gPacked[20 char];

Random(n)
{
	gSeed = gSeed * 1664525 + 1013904223;
	return (gSeed >>> 12) % n;
}
Fill(text[], size, odd)
{
	new n = Random(size);
	for (new i = 0; i < n; i++)
		text[i] = odd && Random(6) == 0 ? Odd[Random(i ? sizeof Odd : 10)] : Letters[Random(sizeof Letters)]; // the first cell says if it's packed
	text[n] = 0;
	return n;
}
Copy(to[], const from[], at, n)
{
	new i;
	for (; i < n && from[at + i]; i++) to[i] = from[at + i];
	to[i] = 0;
}
Compare(const a[], const b[])
{
	for (new nocase = 0; nocase < 2; nocase++)
	{
		gCompare = gCompare * 31 + strcmp(a, b, nocase);
		for (new n = -2; n < 12; n++) gCompare = gCompare * 31 + strcmp(a, b, nocase, n);
	}
}
Find(const a[], const b[])
{
	for (new nocase = 0; nocase < 2; nocase++) for (new start = -2; start < 12; start++)
	{
		new at = strfind(a, b, nocase, start);
		gFind = gFind * 31 + at;
		if (at > 0) gOdd++;
	}
}
OnStack()
{
	new last[7];
	for (new i = 0; i < 7; i++)
	{
		last[i] = 0;
		gLength = gLength * 31 + strlen(last);
		gCompare = gCompare * 31 + strcmp(last, "aaaaab") + strcmp("aaaaaa", last);
		gFind = gFind * 31 + strfind(last, "aa", 0, i - 2);
		last[i] = 'a';
	}
}

main()
{
	print("strings start");
	printf("length %d %d %d", strlen(""), strlen("four"), strlen("a text that is longer than four"));
	printf("compare %d %d %d %d", strcmp("abc", "abc"), strcmp("abc", "ABC"), strcmp("abc", "ABC", 1), strcmp("", "a"));
	printf("compare %d %d %d", strcmp("abcdefgh", "abcdefgx", 0, 7), strcmp("abcdefgh", "abcdefgx"), strcmp("a", ""));
	printf("find %d %d %d %d", strfind("hello world", "WORLD"), strfind("hello world", "WORLD", 1), strfind("hello", ""), strfind("hello", "lo", 0, 4));
	for (new i = 0; i < 20000; i++)
	{
		new odd = i & 1, n = Fill(gA, i & 2 ? 70 : 12, odd);
		gLength = gLength * 31 + strlen(gA);
		for (new j = 0; j < 4; j++) if (j <= n && (j == 0 || (gA[j] >= 0 && gA[j] < 0x1000000))) gLength = gLength * 31 + strlen(gA[j]);
		switch (Random(4))
		{
			case 0: Fill(gB, 70, odd);
			case 1: { Copy(gB, gA, 0, 70); if (n) gB[Random(n)] = 'a'; }
			case 2: { Copy(gB, gA, 0, 70); if (n) gB[Random(n)] ^= 32; }
			case 3: Copy(gB, gA, 0, 70);
		}
		Compare(gA, gB);
		Compare(gB, gA);
		if (n > 1) Copy(gB, gA, Random(n), 1 + Random(5)); else Fill(gB, 3, odd);
		if (gB[0] && Random(3) == 0) gB[0] ^= 32;
		if (gB[0] >= 0 && gB[0] < 0x1000000) Find(gA, gB);
	}
	OnStack();
	printf("checksums %x %x %x, found %d", gLength, gCompare, gFind, gOdd);
	strpack(gPacked, "Packed text");
	printf("packed %d %d %d %d", strlen(gPacked), strcmp(gPacked, "Packed text"), strcmp("packed", gPacked, 1), strfind(gPacked, "text"));
	printf("wrong address %d %d %d %d", lengthAt(-4), lengthAt(cellmax), compareAt(-4, "a", 0, 5), findAt(cellmin, "a", 0, 0));
	print("strings end");
}
