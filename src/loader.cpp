// open.mp component that loads every compiled script (.so or .dll from pawn2native.py) in the server's scripts folder
// and connects each one to the Pawn script it was built from. Needs the open.mp SDK.
#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "script_api.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <sys/mman.h>
#endif

static const char FOLDER[] = "scripts";

// The parts that differ between Windows and Linux.
#ifdef _WIN32
static const std::string EXTENSION = ".dll";
typedef HMODULE Library;
static std::vector<std::string> listFolder() {
	std::vector<std::string> files;
	WIN32_FIND_DATAA entry;
	HANDLE find = FindFirstFileA((std::string(FOLDER) + "\\*").c_str(), &entry);
	if (find == INVALID_HANDLE_VALUE) return files;
	do files.push_back(entry.cFileName);
	while (FindNextFileA(find, &entry));
	FindClose(find);
	return files;
}
static Library openLibrary(const std::string &file) { return LoadLibraryA((std::string(FOLDER) + "\\" + file).c_str()); }
static void *findSymbol(Library library, const char *name) { return (void *)GetProcAddress(library, name); }
static void closeLibrary(Library library) { FreeLibrary(library); }
static std::string lastError() { return "Windows error " + std::to_string(GetLastError()); }
static bool makeWritable(void *code) {
	DWORD old;
	return VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &old) != 0;
}
#else
static const std::string EXTENSION = ".so";
typedef void *Library;
static std::vector<std::string> listFolder() {
	std::vector<std::string> files;
	if (DIR *dir = opendir(FOLDER)) {
		while (dirent *entry = readdir(dir)) files.push_back(entry->d_name);
		closedir(dir);
	}
	return files;
}
static Library openLibrary(const std::string &file) {
	return dlopen((std::string("./") + FOLDER + "/" + file).c_str(), RTLD_NOW | RTLD_LOCAL);
}
static void *findSymbol(Library library, const char *name) { return dlsym(library, name); }
static void closeLibrary(Library library) { dlclose(library); }
static std::string lastError() { return dlerror(); }
static bool makeWritable(void *code) {
	size_t page = (size_t)code & ~(size_t)4095;
	return !mprotect((void *)page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC);
}
#endif

struct Loaded {
	const CompiledScriptApi *api;
	bool attached;
};
static std::vector<Loaded> g_scripts;
static ICore *g_core;

static void logLine(const char *format, ...) {
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof line, format, args);
	va_end(args);
	g_core->printLn("%s", line);
}

// When the server initialises an empty script ("main() {}"), give it a script packed with --embed instead.
// This happens before natives are registered, so everything after it sees a normal script.
typedef int (*AmxInit)(AMX *amx, void *program);
static bool g_replaced; // one empty script at a time
static const CompiledScriptApi *g_packed;
static unsigned char *g_init, g_saved[5];
static int initHook(AMX *amx, void *program);
static void patchInit(bool on) {
	if (on) {
		int distance = (unsigned char *)initHook - (g_init + 5);
		g_init[0] = 0xE9; // jmp
		memcpy(g_init + 1, &distance, 4);
	} else memcpy(g_init, g_saved, 5);
}
static int initHook(AMX *amx, void *program) {
	const int *h = (const int *)program; // size, magic, flags, cod, dat, hea, stp, cip, publics, natives, libraries
	bool empty = !g_replaced && h[8] == h[9] && h[9] == h[10] && h[4] - h[3] < 256;
	patchInit(false);
	if (empty) {
		const int *image = (const int *)g_packed->image;
		void *block = malloc(image[6]); // stp: room for data, heap and stack; the server frees it
		if (block) {
			memcpy(block, image, image[0]);
			program = block;
			g_replaced = true;
			logLine("[pawn2native] empty script replaced by %s", g_packed->name);
		}
	}
	int result = ((AmxInit)g_init)(amx, program);
	patchInit(true);
	return result;
}

struct ScriptLoader final : IComponent, PawnEventHandler, CoreEventHandler {
	PROVIDE_UID(0x34B828CF3AC46F68);
	IPawnComponent *pawn = nullptr;

	StringView componentName() const override { return "Compiled script loader"; }
	SemanticVersion componentVersion() const override { return SemanticVersion(0, 2, 0, 0); }
	void onLoad(ICore *core) override {
		g_core = core;
		core->getEventDispatcher().addEventHandler(this);
	}

	void loadFolder() {
		std::vector<std::string> files;
		for (const std::string &file : listFolder())
			if (file.size() > EXTENSION.size() && file[0] != '.' && file.compare(file.size() - EXTENSION.size(), std::string::npos, EXTENSION) == 0)
				files.push_back(file);
		std::sort(files.begin(), files.end());
		for (const std::string &file : files) {
			Library library = openLibrary(file);
			if (!library) {
				logLine("[pawn2native] can't load %s: %s", file.c_str(), lastError().c_str());
				continue;
			}
			auto get = (const CompiledScriptApi *(*)())findSymbol(library, "pawn2native_script");
			const CompiledScriptApi *api = get ? get() : nullptr;
			if (!api || api->version != PAWN2NATIVE_API) {
				logLine("[pawn2native] %s isn't a compiled script for this loader, rebuild it with pawn2native.py", file.c_str());
				closeLibrary(library);
				continue;
			}
			logLine("[pawn2native] loaded %s%s", file.c_str(), api->image ? " (can replace an empty script)" : "");
			g_scripts.push_back({ api, false });
			if (api->image && g_packed) logLine("[pawn2native] only one script can replace an empty one: using %s, not %s", g_packed->name, api->name);
			else if (api->image) g_packed = api;
		}
	}

	void onInit(IComponentList *components) override {
		pawn = components->queryComponent<IPawnComponent>();
		if (!pawn) return logLine("[pawn2native] no Pawn component");
		loadFolder();
		pawn->getEventDispatcher().addEventHandler(this);
		if (!g_packed) return;
		g_init = (unsigned char *)pawn->getAmxFunctions()[20]; // amx_Init
		memcpy(g_saved, g_init, 5);
		if (makeWritable(g_init)) patchInit(true);
		else logLine("[pawn2native] can't replace empty scripts here, load the real .amx");
	}
	void onAmxLoad(IPawnScript &script) override {
		for (Loaded &s : g_scripts)
			if (s.api->attach(script.GetAMX(), (ExecFn)pawn->getAmxFunctions()[7], logLine)) {
				s.attached = true;
				break;
			}
	}
	void onAmxUnload(IPawnScript &script) override {
		for (Loaded &s : g_scripts)
			if (s.api->detach(script.GetAMX()) && s.api == g_packed) g_replaced = false;
	}
	void onTick(Microseconds, TimePoint) override { // by now the server has loaded its scripts
		g_core->getEventDispatcher().removeEventHandler(this);
		for (Loaded &s : g_scripts)
			if (!s.attached) logLine("[pawn2native] %s: its Pawn script isn't loaded, or was recompiled since. Rebuild it with pawn2native.py", s.api->name);
	}
	void onFree(IComponent *component) override { if (component == pawn) pawn = nullptr; }
	void free() override {
		if (pawn) pawn->getEventDispatcher().removeEventHandler(this);
	}
	void reset() override {}
};
COMPONENT_ENTRY_POINT() {
	static ScriptLoader *component = new ScriptLoader;
	return component;
}
