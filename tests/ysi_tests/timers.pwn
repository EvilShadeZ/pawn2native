// y_timers: defer, repeat, stop and task.
#include "settings.inc"
#include <YSI_Coding\y_timers>
#include "check.inc"

new gDeferred, gRepeated, gStopped, gTasks, gText[32], gArray, Timer:gRepeat;

timer Deferred[200](a, b)
{
	gDeferred += a * 10 + b;
}

timer WithText[100](const string:text[], number)
{
	format(gText, sizeof (gText), "%s %d", text, number);
}

timer WithArray[100](const array[], size)
{
	for (new i = 0; i != size; ++i) gArray += array[i];
}

timer Repeated[100](step)
{
	gRepeated += step;
	if (gRepeated == step * 5) stop gRepeat;
}

timer Stopped[300]()
{
	gStopped++;
}

task Every[250]()
{
	gTasks++;
}

public RunTests()
{
	gDeferred = gRepeated = gStopped = gArray = 0;
	gText[0] = EOS;
	defer Deferred(1, 2);
	defer Deferred[50](3, 4);
	defer WithText("some text", 42);
	new array[4] = {1, 20, 300, 4000};
	defer WithArray(array, sizeof (array));
	gRepeat = repeat Repeated(7);
	new Timer:t = defer Stopped();
	stop t;
	Deferred(5, 6);
	Check("called directly", gDeferred, 56);
}

public FinishTests()
{
	Check("deferred", gDeferred, 102);
	CheckText("text", gText, "some text 42");
	Check("array", gArray, 4321);
	Check("repeated until stopped", gRepeated, 35);
	Check("stopped before it ran", gStopped, 0);
	// 1.5 seconds: 6 times, or one more or less.
	Check("task ran", 4 <= gTasks <= 8, 1);
	gTasks = 0;
}
