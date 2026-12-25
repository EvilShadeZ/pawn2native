// What a compiled script (.so or .dll in the scripts folder) offers to the loader component.
#pragma once
// The number of the format below. Raise it when loader and script can't work with an older one of the other any more:
// both sides compare it, and tests/api_version.py checks that it isn't forgotten. It has to stay the first field.
enum { PAWN2NATIVE_API = 3 };
typedef void (*LogFn)(const char *, ...);
typedef int (*ExecFn)(void *amx, int *result, int index); // amx_Exec
typedef void (*StartFn)(const void *code); // optional export "pawn2native_start", see plugin.cpp
// optional export "pawn2native_watch", see plugin.cpp. before: a copy of the code from before attach, after: room for another
typedef void (*WatchFn)(const void *before, void *after, int tick);
struct CompiledScriptApi {
	int version;
	const char *name;
	unsigned source;                           // checksum of the .amx it was built from
	const unsigned char *image;                // the packed script, only with --embed
	int (*attach)(void *amx, ExecFn exec, LogFn log);      // 1 if it took over the script
	bool (*detach)(void *amx);
};
