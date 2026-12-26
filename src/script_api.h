// What a compiled script (.so or .dll in the scripts folder) offers to the loader component.
#pragma once
// The loader that a script needs: the first one that can run it, not the newest. Every compiled script carries this number, and every
// loader from that one on runs it. Raise it to the loader's VERSION (loader.cpp) when scripts need something new from the loader;
// tests/api_version.py checks that this isn't forgotten. Add new fields at the end. It has to stay the first field.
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
