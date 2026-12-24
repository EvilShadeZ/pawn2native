// Harder uses of y_inline: inside each other, in a hook, called again by themselves, and kept for later.
#include "settings.inc"
#include <YSI_Coding\y_hooks>
#include <YSI_Coding\y_inline>
#include "check.inc"

new gLater, gHooked, Func:gKept<i>;

Each(Func:cb<i>, count)
{
	for (new i = 0; i != count; ++i) @.cb(i);
	Callback_Restore(cb);
}

// Two functions between the inline and its call.
Through(Func:cb<i>, count)
{
	Each(cb, count);
}

Nested()
{
	new outer = 0, inner = 0;
	inline Outer(i)
	{
		new mine = 0;
		inline Inner(j)
		{
			mine += i * 10 + j;
		}
		Each(using inline Inner, 3);
		inner += mine;
		outer++;
	}
	Each(using inline Outer, 4);
	return outer * 1000 + inner;
}

Many(a, b, const text[])
{
	new list[20], Float:f = 1.5, name[8] = "x", calls;
	inline Fill(i)
	{
		list[i] = a + b * i;
		f += 0.5;
		name[0]++;
		calls += strlen(name);
	}
	Through(using inline Fill, 20);
	new sum = 0;
	for (new i = 0; i != 20; ++i) sum += list[i];
	return sum + floatround(f * 10.0) + name[0] + calls + strlen(text);
}

Depth(n)
{
	new result = n;
	inline Add(i)
	{
		result += i + n;
	}
	Each(using inline Add, 2);
	return n ? result + Depth(n - 1) : result;
}

Store(Func:cb<i>)
{
	gKept = cb;
	Indirect_Claim(cb);
}

Keep(start)
{
	new count = start;
	inline Later(add)
	{
		count += add;
		gLater = count;
	}
	Store(using inline Later);
}

forward OnNested(count);
hook OnNested(count)
{
	new sum = 0;
	inline Add(i)
	{
		sum += i;
	}
	Each(using inline Add, count);
	gHooked = sum;
	return 1;
}

public RunTests()
{
	// outer: 4 times, inner: (0 + 1 + 2) * 4 + (0 + 10 + 20 + 30) * 3
	Check("inline in inline", Nested(), 4192);
	// 20 * 3 + 7 * 190 = 1390, 11.5 * 10 = 115, 'x' + 20 = 140, 20, 4
	Check("many variables", Many(3, 7, "text"), 1669);
	// 7 + 6 + 4 ... each level: n + (0 + n) + (1 + n)
	Check("calls itself", Depth(3), 22);
	CallLocalFunction("OnNested", "i", 5);
	Check("in a hook", gHooked, 10);
	Keep(100);
	Keep(500);
	@.gKept(1);
	@.gKept(2);
	Check("kept, called twice", gLater, 503);
}

public FinishTests()
{
	@.gKept(4);
	Check("kept, called much later", gLater, 507);
	Indirect_Release(gKept);
}
