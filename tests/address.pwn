// Calls of functions by their address, the way string and SQLite libraries make them with #emit. No includes.
native printf(const format[], {Float, _}:...);
native print(const text[]);
native heapspace();
native numargs();
native getarg(arg, index = 0);

native tickcount(&granularity = 0);

forward Listed(a, b);

new gFunction, gCalls;

add(a, b) { gCalls++; return a * 10 + b; }
subtract(a, b) { gCalls++; return a - b; }
total(...)
{
	new sum;
	for (new i = 0; i < numargs(); i++) sum += getarg(i);
	return sum;
}
public Listed(a, b) { return a * 100 + b; }
bad(index)
{
	new small[4];
	return small[index];
}

// The function is fixed.
fixed(a, b)
{
	new result;
	#emit PUSH.S b
	#emit PUSH.S a
	#emit PUSH.C 8
	#emit LCTRL 6
	#emit ADD.C 28
	#emit PUSH.pri
	#emit CONST.pri add
	#emit SCTRL 6
	#emit STOR.S.pri result
	return result;
}
// The return address is behind an instruction that never runs, and only there for the number of arguments of the native.
skips(a, b)
{
	new result = 1;
	#emit PUSH.S b
	#emit PUSH.S a
	#emit PUSH.C 8
	#emit LCTRL 6
	#emit ADD.C 36
	#emit PUSH.pri
	#emit CONST.pri subtract
	#emit SCTRL 6
	#emit SYSREQ.C print
	#emit STOR.S.pri result
	return result;
}
// Only known when it runs: from an argument, a global, and with the extra instruction for a JIT.
argument(function, a, b)
{
	new result;
	#emit PUSH.S b
	#emit PUSH.S a
	#emit PUSH.C 8
	#emit LCTRL 6
	#emit ADD.C 28
	#emit PUSH.pri
	#emit LOAD.S.pri function
	#emit SCTRL 6
	#emit STOR.S.pri result
	return result;
}
global(a, b)
{
	#emit PUSH.S b
	#emit PUSH.S a
	#emit PUSH.C 8
	#emit LCTRL 6
	#emit ADD.C 36
	#emit LCTRL 8
	#emit PUSH.pri
	#emit LOAD.pri gFunction
	#emit SCTRL 6
	#emit RETN
	return 0;
}
// Passes on all of its own arguments.
passOn(...)
{
	new result, count = numargs(), at = 12 + (count - 1) * 4;
	for (new i = count; i > 0; i--, at -= 4)
	{
		#emit LCTRL 5
		#emit LOAD.S.alt at
		#emit ADD
		#emit LOAD.I
		#emit PUSH.pri
	}
	count *= 4;
	#emit PUSH.S count
	#emit LCTRL 6
	#emit ADD.C 28
	#emit PUSH.pri
	#emit CONST.pri total
	#emit SCTRL 6
	#emit STOR.S.pri result
	return result;
}
countDown(function, n)
{
	if (n <= 0) return 1000;
	return n + argument(function, function, n - 1);
}
stock used() { return add(1, 1) + subtract(1, 1) + total(1) + bad(0) + countDown(0, 0); }

addressOf(index)
{
	new at;
	switch (index)
	{
		case 0: {
			#emit CONST.pri add
			#emit STOR.S.pri at
		}
		case 1: {
			#emit CONST.pri subtract
			#emit STOR.S.pri at
		}
		case 2: {
			#emit CONST.pri Listed
			#emit STOR.S.pri at
		}
		case 3: {
			#emit CONST.pri bad
			#emit STOR.S.pri at
		}
		case 4: {
			#emit CONST.pri countDown
			#emit STOR.S.pri at
		}
	}
	return at;
}
speed(function)
{
	new sum, start = tickcount();
	for (new i = 0; i < 3000000; i++) sum += fixed(i, 3);
	printf("TIME fixed %d", tickcount() - start);
	start = tickcount();
	for (new i = 0; i < 3000000; i++) sum += argument(function, i, 3);
	printf("TIME argument %d", tickcount() - start);
	printf("sums %d", sum);
}

main()
{
	if (heapspace() < 0) used();
	print("address start");
	new space = heapspace();
	printf("fixed %d %d", fixed(4, 2), fixed(-1, 7));
	printf("skips %d", skips(50, 8));
	for (new i = 0; i < 3; i++)
	{
		gFunction = addressOf(i);
		printf("%d: argument %d, global %d", i, argument(gFunction, 9, 4), global(7, 3));
	}
	printf("all arguments %d %d", passOn(1, 2, 3, 4, 5), passOn(70));
	printf("each other %d", countDown(addressOf(4), 20));
	speed(addressOf(0));
	printf("calls %d, space %d", gCalls, space - heapspace());
	print("before bad index");
	argument(addressOf(3), 1000, 0);
	print("not reached");
}
