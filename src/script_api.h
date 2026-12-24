// What a compiled script (.so or .dll in the scripts folder) offers to the loader component.
#pragma once
enum { PAWN2NATIVE_API = 1 };
typedef void (*LogFn)(const char *, ...);
struct CompiledScriptApi {
	int version;
	const char *name;
	const unsigned char *image;                // the packed script, only with --embed
	int (*attach)(void *amx, LogFn log);       // 1 if this is the script it was built from
	bool (*detach)(void *amx);
};
