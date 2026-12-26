// open.mp component that loads every compiled script (.so or .dll from pawn2native.py) in the server's scripts folder
// and connects each one to the Pawn script it was built from. Needs the open.mp SDK.
#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "script_api.h"
#include "direct.h"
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
#include "hook.h"

// The loader's own version, raised only when the loader changes, for its own releases (tag loader-v0.7.0, together with crashdetect).
// Scripts say which version they need (NEEDS_LOADER in plugin.cpp). The compiler has another version, in pawn2native.py.
static const int VERSION[] = { 0, 7, 0 };
// The loader runs scripts with every number from this one up to its own. When the number goes up, look at everything the
// loader reads from a script: an older one doesn't have the new parts. 1 (only release 0.1.0) had no checksum of its .amx.
static const int OLDEST_API = 3; // the number is what scripts and loaders from before 0.7.0 go by
static const char FOLDER[] = "scripts";
static const int WATCH_TICKS = 200; // about a second: some libraries wait a few ticks before they change the script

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
#endif

typedef std::filesystem::file_time_type FileTime;
struct Loaded {
	const CompiledScriptApi *api;
	bool attached;
	StartFn start;
	WatchFn watch;
	std::vector<unsigned char> code, after; // from before the script ran, until it has started; what it should be now
	int ticks;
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

static const int LOADER = LOADER_VERSION(VERSION[0], VERSION[1], VERSION[2]);
static std::string versionName(int version) {
	return std::to_string(version / 10000) + "." + std::to_string(version / 100 % 100) + "." + std::to_string(version % 100);
}

// Nothing else in the api can be read then, its other fields may be in different places.
static void wrongVersion(const std::string &file, bool tooNew, int needs) {
	const char *line = "[pawn2native] ##############################################################################";
	const char *loader = EXTENSION == ".dll" ? "pawn2native-loader.dll" : "pawn2native-loader.so";
	logLine("%s", line);
	logLine("%s", line);
	logLine("[pawn2native] ##");
	if (tooNew) {
		logLine("[pawn2native] ##   YOUR LOADER IS TOO OLD FOR THIS SCRIPT:  %s", file.c_str());
		logLine("[pawn2native] ##");
		if (needs > LOADER) logLine("[pawn2native] ##   It needs loader %s or newer. You have loader %s.", versionName(needs).c_str(), versionName(LOADER).c_str());
		else logLine("[pawn2native] ##   It needs a newer one. You have loader %s.", versionName(LOADER).c_str());
		logLine("[pawn2native] ##");
		logLine("[pawn2native] ##   HOW TO FIX IT:");
		logLine("[pawn2native] ##   1. Download the newest %s:", loader);
		logLine("[pawn2native] ##      https://github.com/EvilShadeZ/pawn2native/releases");
		logLine("[pawn2native] ##   2. Put it in the server's components folder, over the old one.");
		logLine("[pawn2native] ##   3. Restart the server.");
	} else {
		logLine("[pawn2native] ##   THIS COMPILED SCRIPT IS TOO OLD FOR YOUR LOADER:  %s", file.c_str());
		logLine("[pawn2native] ##");
		logLine("[pawn2native] ##   You have loader %s, which can't run scripts that are this old.", versionName(LOADER).c_str());
		logLine("[pawn2native] ##");
		logLine("[pawn2native] ##   HOW TO FIX IT:");
		logLine("[pawn2native] ##   1. Download the newest pawn2native:");
		logLine("[pawn2native] ##      https://github.com/EvilShadeZ/pawn2native/releases");
		logLine("[pawn2native] ##   2. Compile the script again with it.");
		logLine("[pawn2native] ##   3. Restart the server.");
	}
	logLine("[pawn2native] ##");
	logLine("[pawn2native] ##   Until then the compiled script is NOT used. The .amx runs as normal, slower Pawn.");
	logLine("[pawn2native] ##   If the server loads an empty script (--embed), your real script does NOT run at all.");
	logLine("[pawn2native] ##");
	logLine("%s", line);
	logLine("%s", line);
}

static unsigned checksum(const void *data, size_t size) { // CRC-32, the same as Python's zlib.crc32
	static unsigned table[256];
	if (!table[1])
		for (unsigned i = 0; i < 256; i++) {
			unsigned c = i;
			for (int bit = 0; bit < 8; bit++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
			table[i] = c;
		}
	unsigned crc = ~0u;
	for (const unsigned char *p = (const unsigned char *)data, *end = p + size; p < end; p++) crc = table[(crc ^ *p) & 255] ^ crc >> 8;
	return ~crc;
}

// The whole script file, or nothing if it isn't a complete .amx.
static std::vector<int> readScript(const std::string &path) {
	std::vector<int> script;
	if (FILE *f = fopen(path.c_str(), "rb")) {
		int h[15]; // the header, see initHook
		if (fread(h, 1, 60, f) == 60 && (h[1] & 0xFFFF) == 0xF1E0 && h[0] >= 60 && h[6] >= h[0]) {
			script.resize((h[0] + 3) / 4);
			rewind(f);
			if (fread(script.data(), 1, h[0], f) != (size_t)h[0]) script.clear();
		}
		fclose(f);
	}
	return script;
}

// Every script passes here when the server initialises it, still exactly as in its file. Its checksum tells later
// whether a compiled script belongs to it. An empty script ("main() {}") is replaced by the one packed with --embed,
// or by that script's .amx if that is newer. This happens before natives are registered, so everything after it
// sees a normal script.
typedef int (*AmxInit)(AMX *amx, void *program);
static std::map<AMX *, unsigned> g_checksums;
static AMX *g_replaced; // one empty script at a time
static const CompiledScriptApi *g_packed;
static FileTime g_packedTime; // of the file when it was loaded
static unsigned char *g_init, g_saved[5];
static int initHook(AMX *amx, void *program);
static void patchInit(bool on) {
	if (on) {
		int distance = (unsigned char *)initHook - (g_init + 5);
		g_init[0] = 0xE9; // jmp
		memcpy(g_init + 1, &distance, 4);
	} else memcpy(g_init, g_saved, 5);
}
// The .amx the packed script was built from, if it is still there and was changed later.
static std::vector<int> newerScript() {
	for (const char *folder : { "gamemodes/", "filterscripts/" }) {
		const std::string path = folder + std::string(g_packed->name) + ".amx";
		std::error_code error;
		FileTime time = std::filesystem::last_write_time(path, error);
		if (error) continue;
		std::vector<int> script = readScript(path);
		if (script.empty() || checksum(script.data(), script[0]) == g_packed->source) return {};
		if (time > g_packedTime) {
			logLine("[pawn2native] %s is newer than the compiled script and runs as normal Pawn. Compile it with pawn2native.py", path.c_str());
			return script;
		}
		logLine("[pawn2native] %s is different but older than the compiled script, using the compiled one", path.c_str());
		return {};
	}
	return {};
}
static int initHook(AMX *amx, void *program) {
	const int *h = (const int *)program; // size, magic, flags, cod, dat, hea, stp, cip, publics, natives, libraries
	bool empty = g_packed && !g_replaced && h[8] == h[9] && h[9] == h[10] && h[4] - h[3] < 256;
	unsigned char current[5]; // PawnPlus and others can have a hook of their own there
	memcpy(current, g_init, 5);
	patchInit(false);
	unsigned sum = empty ? 0 : checksum(program, h[0]);
	if (empty) {
		std::vector<int> newer = newerScript();
		const int *image = newer.empty() ? (const int *)g_packed->image : newer.data();
		void *block = malloc(image[6]); // stp: room for data, heap and stack; the server frees it
		if (block) {
			memcpy(block, image, image[0]);
			program = block;
			g_replaced = amx;
			sum = newer.empty() ? g_packed->source : 0;
			logLine("[pawn2native] empty script replaced by %s", g_packed->name);
		}
	}
	g_checksums[amx] = sum;
	int result = ((AmxInit)g_init)(amx, program);
	memcpy(g_init, current, 5);
	return result;
}

// Compiled callbacks start directly instead of through the interpreter, and go on in compiled code after a pause. The server
// and plugins start them with amx_Exec. This hooks it before the plugins load, so one that hooks it as well (PawnPlus for
// example) still sees every callback first, and gets here when it calls the original.
// "pawn2native": { "direct_callbacks": false } in config.json turns it off.
typedef int (*AmxExec)(AMX *amx, int *result, int index);
static AmxExec g_exec; // the original
static std::vector<DirectFn> g_direct;
static int execHook(AMX *amx, int *result, int index) {
	if (index != -1) // AMX_EXEC_MAIN
		for (DirectFn direct : g_direct) {
			const int answer = direct(amx, result, index, (ServerExec)g_exec);
			if (answer >= 0) return answer;
			if (answer == DIRECT_CONTINUE) { index = -2; break; } // AMX_EXEC_CONT
		}
	return g_exec(amx, result, index);
}
struct ExecHook final : ExecHookExtension {
	bool done = false;
	void reset() override {}
	void install(IComponentList &components) override {
		if (done) return;
		done = true;
		const bool *wanted = g_core->getConfig().getBool("pawn2native.direct_callbacks");
		IPawnComponent *pawn = components.queryComponent<IPawnComponent>();
		if ((wanted && !*wanted) || !pawn) return;
		if (crashdetectPlugin(g_core->getConfig())) {
			if (wanted) logLine("[pawn2native] direct_callbacks doesn't work together with the crashdetect plugin, callbacks start as usual");
			return;
		}
		g_exec = (AmxExec)hook((unsigned char *)pawn->getAmxFunctions()[7], (void *)execHook);
		logLine(g_exec ? "[pawn2native] compiled callbacks start directly (direct_callbacks)"
			: "[pawn2native] direct_callbacks doesn't work with this server version, callbacks start as usual");
	}
};
static ExecHook g_execHook;

struct ScriptLoader final : IComponent, PawnEventHandler, CoreEventHandler {
	PROVIDE_UID(0x34B828CF3AC46F68);
	IPawnComponent *pawn = nullptr;
	bool ticked = false;

	StringView componentName() const override { return "Compiled script loader"; }
	SemanticVersion componentVersion() const override { return SemanticVersion(VERSION[0], VERSION[1], VERSION[2], 0); }
	void onLoad(ICore *core) override {
		g_core = core;
		core->getEventDispatcher().addEventHandler(this);
		addExtension(&g_execHook, false);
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
			auto needsLoader = (NeedsFn)findSymbol(library, "pawn2native_needs_loader");
			const int needs = needsLoader ? needsLoader() : 0;
			const bool tooNew = api && (api->version > PAWN2NATIVE_API || needs > LOADER);
			if (!api || tooNew || api->version < OLDEST_API) {
				if (api) wrongVersion(file, tooNew, needs);
				else logLine("[pawn2native] %s isn't a script compiled by pawn2native, ignoring it", file.c_str());
				closeLibrary(library);
				continue;
			}
			logLine("[pawn2native] loaded %s%s", file.c_str(), api->image ? " (can replace an empty script)" : "");
			std::error_code error;
			FileTime time = std::filesystem::last_write_time(std::string(FOLDER) + "/" + file, error);
			g_scripts.push_back({ api, false, (StartFn)findSymbol(library, "pawn2native_start"),
				(WatchFn)findSymbol(library, "pawn2native_watch"), {}, {}, 0 });
			if (auto direct = (DirectFn)findSymbol(library, "pawn2native_direct")) g_direct.push_back(direct);
			if (api->image && g_packed) logLine("[pawn2native] only one script can replace an empty one: using %s, not %s", g_packed->name, api->name);
			else if (api->image) { g_packed = api; g_packedTime = time; }
		}
	}

	void onInit(IComponentList *components) override {
		pawn = components->queryComponent<IPawnComponent>();
		if (!pawn) return logLine("[pawn2native] no Pawn component");
		logLine("[pawn2native] loader %s", versionName(LOADER).c_str());
		loadFolder();
		pawn->getEventDispatcher().addEventHandler(this);
		g_execHook.install(*components);
		if (g_scripts.empty()) return;
		g_init = (unsigned char *)pawn->getAmxFunctions()[20]; // amx_Init
		memcpy(g_saved, g_init, 5);
		if (makeWritable(g_init)) patchInit(true);
		else logLine("[pawn2native] can't watch scripts being loaded here, everything runs as normal Pawn");
	}
	void onAmxLoad(IPawnScript &script) override {
		auto sum = g_checksums.find(script.GetAMX());
		if (sum == g_checksums.end()) return;
		const unsigned char *base = *(unsigned char **)script.GetAMX(); // AMX starts with it
		const int *h = (const int *)base;
		for (Loaded &s : g_scripts) {
			if (s.api->source != sum->second) continue;
			std::vector<unsigned char> code(base + h[3], base + h[4]);
			if (!s.api->attach(script.GetAMX(), (ExecFn)pawn->getAmxFunctions()[7], logLine)) continue;
			s.attached = true;
			s.code.swap(code);
			s.ticks = 0;
			if (s.watch) {
				s.after.resize(s.code.size());
				s.watch(s.code.data(), s.after.data(), 0);
			}
			break;
		}
	}
	void onAmxUnload(IPawnScript &script) override {
		for (Loaded &s : g_scripts) if (s.api->detach(script.GetAMX())) { s.code.clear(); s.after.clear(); }
		g_checksums.erase(script.GetAMX());
		if (g_replaced == script.GetAMX()) g_replaced = nullptr;
	}
	void onTick(Microseconds, TimePoint) override { // by now the server has loaded its scripts
		for (Loaded &s : g_scripts)
			if (!s.code.empty()) {
				if (!s.ticks++ && s.start) s.start(s.code.data());
				if (s.watch && s.ticks <= WATCH_TICKS) { s.watch(s.code.data(), s.after.data(), s.ticks); continue; }
				if (s.watch) s.watch(nullptr, nullptr, s.ticks);
				std::vector<unsigned char>().swap(s.code);
				std::vector<unsigned char>().swap(s.after);
			}
		if (ticked) return;
		ticked = true;
		for (Loaded &s : g_scripts)
			if (!s.attached) logLine("[pawn2native] %s: its Pawn script isn't loaded, or was changed since. A changed script runs as normal Pawn until you compile it with pawn2native.py", s.api->name);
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
