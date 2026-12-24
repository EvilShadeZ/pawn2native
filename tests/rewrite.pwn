// A script that rewrites its own code at startup, like ___ in pp_va, and compiled code calling functions left in Pawn.
#pragma rational Float
native printf(const format[], {Float, _}:...);
native print(const text[]);
native CallLocalFunction(const name[], const specifiers[], {Float, _}:...);

new gArray[4] = {1, 2, 3, 4};

placeholder(value)
{
	#pragma unused value
	print("not rewritten");
	#emit HALT 10
	return 0;
}
target(value)
	return value * 2;
user(value)
	return placeholder(value);
other(value)
	return target(value);
afterOther()
	return 0;

// Copies the code of other() over user(), which has the same shape.
rewrite()
{
	new from, to, end, base;
	#emit LCTRL 1
	#emit MOVE.alt
	#emit LCTRL 0
	#emit SUB
	#emit STOR.S.pri base
	#emit CONST.pri other
	#emit STOR.S.pri from
	#emit CONST.pri user
	#emit STOR.S.pri to
	#emit CONST.pri afterOther
	#emit STOR.S.pri end
	for (new i = from; i < end; i += 4)
	{
		new source = base + i, dest = base + to + i - from;
		#emit LREF.S.pri source
		#emit SREF.S.pri dest
	}
}
// These read their caller's frame, so they stay in Pawn.
callerFrame()
{
	new frame;
	#emit LOAD.S.pri 0
	#emit STOR.S.pri frame
	return frame;
}
argumentBytes()
{
	new bytes;
	#emit LOAD.S.pri 0
	#emit ADD.C 8
	#emit LOAD.I
	#emit STOR.S.pri bytes
	return bytes;
}
three(a, b, c)
	return argumentBytes() + a + b + c;
frames()
{
	new mine;
	#emit LCTRL 5
	#emit STOR.S.pri mine
	return callerFrame() == mine;
}
text(n)
{
	new out[16] = "frame ok";
	if (!callerFrame()) out[0] = '?';
	out[8] = '0' + n;
	return out;
}
join(const a[], const b[], &count = 5)
{
	count += callerFrame() ? 1 : 0;
	printf("%s, %s, %d", a, b, count);
}
first(const s[])
	return s[0];
bounce(n)
{
	if (!callerFrame()) return -1;
	return n ? back(n - 1) + 1 : 0;
}
back(n)
	return bounce(n) + 1;
inPawn(index)
	return callerFrame() ? gArray[index] : 0;

forward fails(index);
public fails(index)
	return inPawn(index);

main()
{
	new flags, count = 7;
	print("rewrite start");
	rewrite();
	printf("rewritten %d", user(21));
	printf("frames %d, arguments %d", frames(), three(1, 2, 3));
	join(text(1), text(2));
	join(text(3), "x", count);
	printf("count %d, bounce %d", count, bounce(40));
	#emit ZERO.pri
	#emit LCTRL 9
	#emit STOR.S.pri flags
	printf("flags %d", flags != 0);
	printf("good index %d", CallLocalFunction("fails", "d", 3));
	CallLocalFunction("fails", "d", 4);
	for (new i; i < 20000; i++) count += three(i, first(text(1)), bounce(3));
	printf("sum %d", count);
	print("before bad index");
	inPawn(9);
	print("not reached");
}
