// What a compiled script (.so or .dll in the scripts folder) offers to the loader component.
#pragma once
// The number of the format below, which every compiled script carries. It is not the version of the loader or the compiler: it only goes up when
// this format changes, and tests/api_version.py checks that this isn't forgotten. A newer loader still has to run scripts
// with an older number (OLDEST_API in loader.cpp), so add new fields at the end. It has to stay the first field.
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
