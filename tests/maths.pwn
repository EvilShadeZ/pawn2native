// The natives that are built in without --slow-maths. Every result goes into a checksum per native, and odd values are also printed.
#include <open.mp>
#pragma warning disable 213, 214, 239

new const Odd[] = {
	0, 0x80000000, 1, 0x80000001, 0x007FFFFF, 0x00800000, // zeros and the smallest numbers
	0x3EFFFFFF, 0x3F000000, 0xBF000000, 0xBF000001, 0x3F800000, 0xBF800000, 0x3FC00000, 0xBFC00000, 0x40200000, 0xC0200000, // 0.5, 1, 1.5, 2.5
	0x3F800001, 0xBF800001, 0x41200000, 0x43340000, 0xC3340000, 0x43870000, // just over 1, 10, 180, 270
	0x4AFFFFFF, 0xCAFFFFFF, 0x4B000001, 0xCB000001, 0x4EFFFFFF, 0x4F000000, 0xCF000000, 0xCF000001, 0x5F000000, 0x7F7FFFFF, // too large for a cell
	0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000, 0x7FC12345, 0x7F800001, 0xFF812345 // infinity and "not a number"
};
new const Names[][] = { "floatsqroot", "floatabs", "round", "floor", "ceil", "tozero", "method 7", "sin", "sin degrees", "sin grades",
	"cos", "cos degrees", "cos grades", "tan", "tan degrees", "tan grades", "asin", "acos", "atan", "atan2", "min", "max", "clamp",
	"add", "subtract", "multiply", "divide", "float", "compare", "fraction", "power", "logarithm", "logarithm 10" };
new Sums[sizeof Names];

Calculate(which, a, b, c)
{
	new Float:f = Float:a, method = 7;
	switch (which)
	{
		case 0: return _:floatsqroot(f);
		case 1: return _:floatabs(f);
		case 2: return floatround(f);
		case 3: return floatround(f, floatround_floor);
		case 4: return floatround(f, floatround_ceil);
		case 5: return floatround(f, floatround_tozero);
		case 6: return floatround(f, floatround_method:method);
		case 7: return _:floatsin(f);
		case 8: return _:floatsin(f, degrees);
		case 9: return _:floatsin(f, grades);
		case 10: return _:floatcos(f);
		case 11: return _:floatcos(f, degrees);
		case 12: return _:floatcos(f, grades);
		case 13: return _:floattan(f);
		case 14: return _:floattan(f, degrees);
		case 15: return _:floattan(f, grades);
		case 16: return _:asin(f);
		case 17: return _:acos(f);
		case 18: return _:atan(f);
		case 19: return _:atan2(f, Float:b);
		case 20: return min(a, b);
		case 21: return max(a, b);
		case 22: return b <= c ? clamp(a, b, c) : 0;
		case 23: return _:(f + Float:b);
		case 24: return _:(f - Float:b);
		case 25: return _:(f * Float:b);
		case 26: return _:(f / Float:b);
		case 27: return _:float(a);
		case 28: return floatcmp(f, Float:b);
		case 29: return _:floatfract(f);
		case 30: return _:floatpower(f, Float:b);
		case 31: return f <= 0.0 || Float:b <= 0.0 ? 0 : _:floatlog(f, Float:b);
		case 32: return f <= 0.0 ? 0 : _:floatlog(f);
	}
	return 0;
}

All(a, b, c) for (new i; i < sizeof Names; i++) Sums[i] = Sums[i] * 31 + Calculate(i, a, b, c);

main() {}
public OnGameModeInit()
{
	print("maths start");
	for (new i; i < sizeof Odd; i++)
	{
		for (new n; n < 20; n++) printf("%s %x: %x", Names[n], Odd[i], Calculate(n, Odd[i], Odd[(i + 7) % sizeof Odd], 0));
		for (new n = 29; n < sizeof Names; n++) printf("%s %x: %x", Names[n], Odd[i], Calculate(n, Odd[i], Odd[(i + 7) % sizeof Odd], 0));
		for (new j; j < sizeof Odd; j++) for (new k; k < sizeof Odd; k++) All(Odd[i], Odd[j], Odd[k]);
	}
	new seed = 1;
	for (new i; i < 300000; i++) // any bits at all
	{
		new a = seed = seed * 1664525 + 1013904223, b = seed = seed * 1664525 + 1013904223;
		All(a ^ (a >>> 15), b ^ (b >>> 15), a);
	}
	for (new i = -100000; i < 100000; i++) All(_:(float(i) / 256.0), _:(float(i % 777) / 3.0), i); // everyday values
	for (new i = -1000; i <= 1000; i++) All(_:(float(i) / 1000.0), i, i + 5);
	for (new i; i < sizeof Names; i++) printf("%s: %x", Names[i], Sums[i]);
	printf("nested %.4f", floatsqroot(floatabs(floatsin(1.0) - floatcos(2.0)) + float(max(3, min(9, 7)))));
	printf("clamp %d", clamp(5, 3, Sums[0] - Sums[0])); // the minimum is above the maximum: a script error
	print("not reached");
	return 1;
}
