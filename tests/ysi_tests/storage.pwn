// y_remote, y_hashmap and y_ini: functions called by name, a hash map and a file.
#include "settings.inc"
#include <YSI_Coding\y_remote>
#include <YSI_Data\y_hashmap>
#include <YSI_Storage\y_ini>
#include "check.inc"

enum E_WORD
{
	E_WORD_NAME[32],
	E_WORD_HASH[HASH_MAP_DATA]
}

new gWords[4][E_WORD], HashMap:gMap<>, gIni[64], gIniNumber, Float:gIniFloat;

remotefunc stock RemoteAdd(a, const string:text[], const array[], size)
{
	new sum = a + strlen(text);
	for (new i = 0; i != size; ++i) sum += array[i];
	return sum;
}

INI:ysitest[first](name[], value[])
{
	INI_Int("number", gIniNumber);
	INI_String("text", gIni);
	return 0;
}

INI:ysitest[second](name[], value[])
{
	INI_Float("float", gIniFloat);
	return 0;
}

public RunTests()
{
	new array[3] = {10, 20, 30};
	Check("remote function", localfunc RemoteAdd(1, "four", array, sizeof (array)), 65);

	HashMap_Init(gMap, gWords, E_WORD_HASH);
	HashMap_Add(gMap, "apple", 0);
	HashMap_Add(gMap, "pear", 2);
	Check("hash map finds", HashMap_Get(gMap, "pear"), 2);
	Check("hash map misses", HashMap_Get(gMap, "plum"), -1);
	HashMap_RemoveKey(gMap, "pear");
	Check("hash map removed", HashMap_Get(gMap, "pear"), -1);
	Check("hash map keeps the other", HashMap_Get(gMap, "apple"), 0);
	HashMap_RemoveKey(gMap, "apple");

	new INI:ini = INI_Open("ysitest.ini");
	INI_SetTag(ini, "first");
	INI_WriteInt(ini, "number", 1234);
	INI_WriteString(ini, "text", "some words");
	INI_SetTag(ini, "second");
	INI_WriteFloat(ini, "float", 2.5);
	INI_Close(ini);
	gIniNumber = 0;
	gIniFloat = 0.0;
	gIni[0] = EOS;
	INI_Load("ysitest.ini");
	Check("ini number", gIniNumber, 1234);
	CheckText("ini text", gIni, "some words");
	Check("ini float", floatround(gIniFloat * 100.0), 250);
}

public FinishTests()
{
}
