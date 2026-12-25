// Optional open.mp component: reports script errors and server crashes, with the script, the callback and (for scripts compiled
// with -d2 or -d3) the function, line and values. For compiled scripts and plain Pawn. Needs the open.mp SDK.
//
// It replaces nothing: amx_Exec, which starts every callback, first notes what it is about to run. Everything else happens only
// after something went wrong. The interpreter forgets most of its registers when it stops with an error, but they are still on
// the C stack right after it returned. Where exactly is measured once at startup with a tiny script, see calibrate().
#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>
#include <Server/Components/Console/console.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <intrin.h>
#define NOINLINE __declspec(noinline)
#define UNLIKELY(x) (x)
#else
#include <dlfcn.h>
#include <elf.h>
#include <execinfo.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <x86intrin.h>
#include <unistd.h>
#define NOINLINE __attribute__((noinline))
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#endif

enum { STUB_RETURN = 0x7F000000 }; // from plugin.cpp: where a Pawn function goes back to compiled code
enum { HOLLOW = 26 };              // from hollow.py: "halt 26" stands where --embed left out the Pawn code
enum { CONST_PRI = 11, LCTRL = 31, PUSH_C = 39, PROC_ = 46, CALL = 49, SDIV = 73, SDIV_ALT = 74, UDIV = 76, UDIV_ALT = 77, HALT = 120, BOUNDS = 121,
	SYSREQ_C = 123, CASETBL = 130, SYSREQ_N = 135, OPCODES = 158 };
// Operands per opcode, from amx.h. casetbl is as long as its first operand says.
static const char OPERANDS[OPCODES + 1] =
	"0111111110111111111111101010111110000011110011000101111111111111100011110000000000000001100110000000"
	"0000011001100011011111010000010001020022223333444455552222";

static ICore *g_core;
static IPawnComponent *g_pawn;
typedef int (*ExecFn)(AMX *amx, cell *result, int index);
static ExecFn g_exec; // the original amx_Exec

static void logLine(const char *format, ...) {
	char line[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof line, format, args);
	va_end(args);
	g_core->printLn("[crashdetect] %s", line);
}

// ---- What is running ----

typedef std::vector<std::string> Lines;

struct Running { // one amx_Exec, kept on the C stack
	AMX *amx;
	int index;
	cell stk, cip, frm; // of the AMX when it started, so of the function that was running before
	Running *outer;
	volatile ucell *top = nullptr; // see run(): the interpreter's variables are at a fixed distance
	// After a native ran another callback in this script, the AMX still says where that one ended. Then the place is the one before.
	cell endCip = -1, endFrm = 0, beforeCip = 0, beforeFrm = 0;
	const Lines *failed = nullptr; // it stopped with an error, and this is what was running. Only while OnRuntimeError runs
	std::pair<cell, cell> place() const {
		if (amx->cip == endCip && amx->frm == endFrm) return { beforeCip, beforeFrm };
		return { cell(amx->cip), cell(amx->frm) };
	}
};
static std::atomic<Running *> g_running; // changed by the main thread only
static inline Running begin(AMX *amx, int index, Running *outer) {
	Running r = { amx, index, amx->stk, amx->cip, amx->frm, outer };
	if (outer && outer->amx == amx) { // a second callback from the same native
		const auto place = outer->place();
		r.cip = place.first; r.frm = place.second;
	}
	return r;
}
static inline void end(const Running &r) {
	for (Running *o = r.outer; o; o = o->outer) {
		if (o->amx != r.amx) continue;
		o->endCip = r.amx->cip; o->endFrm = r.amx->frm;
		o->beforeCip = r.cip; o->beforeFrm = r.frm;
		break;
	}
}
static uintptr_t g_thread; // plugins can run scripts in other threads, those are left alone
static inline uintptr_t thisThread() {
#ifdef _WIN32
	return __readfsdword(0x18);
#else
	uintptr_t id;
	__asm__("movl %%gs:0, %0" : "=r"(id));
	return id;
#endif
}

// ---- Scripts ----

#pragma pack(push, 1)
struct DebugHeader { int size; unsigned short magic; char file, amx; short flags; unsigned short files, lines, symbols, tags, automatons, states; };
struct DebugLine { ucell address; int line; };
struct DebugSymbol { cell address; short tag; ucell start, end; char ident, vclass; short dims; char name[1]; };
#pragma pack(pop)
enum { VARIABLE = 1, REFERENCE, ARRAY, REFARRAY, FUNCTION = 9 };

struct Script {
	AMX *amx;
	std::string name;             // empty: not known yet
	std::vector<ucell> functions; // where each one starts
	std::vector<std::pair<ucell, int>> natives; // every native call: the address after it, and which one
	std::vector<char> debug;      // the debug information from the .amx, if it has any
	std::vector<std::pair<ucell, const char *>> files;
	const DebugLine *lines = nullptr;
	size_t lineCount = 0;
	std::vector<const DebugSymbol *> symbols;
	std::map<short, const char *> tags;
	struct Compiled { uintptr_t from, to; ucell address; }; // the machine code of one function
	std::vector<Compiled> compiled;     // only for a profile, see readCompiled()
	uintptr_t moduleFrom = 0, moduleTo = 0; // the whole .so or .dll
	uintptr_t linksFrom = 0, linksTo = 0;   // its jumps to the C library
	int onError = -1;             // its OnRuntimeError, if it has one
	const void *compiledFor = nullptr;  // the amx->callback it was read for
	std::atomic<bool> ready{ false };
};
static std::vector<Script *> g_scripts;
static std::mutex g_scriptsLock; // the profiler's thread uses them too
static ucell g_opcodes[OPCODES]; // how each opcode looks in memory: on Linux the server replaces them with addresses

static Script *find(AMX *amx) {
	for (Script *s : g_scripts) if (s->amx == amx) return s;
	return nullptr;
}
static const AMX_HEADER *header(AMX *amx) { return (const AMX_HEADER *)amx->base; }
static ucell codeSize(AMX *amx) { return header(amx)->dat - header(amx)->cod; }
static unsigned char *data(AMX *amx) { return amx->data ? amx->data : amx->base + header(amx)->dat; }
static cell memory(AMX *amx, cell address) { return *(cell *)(data(amx) + address); }
static bool isMemory(AMX *amx, cell address) { return address >= 0 && !(address & 3) && address < amx->stp; }
static bool isCode(AMX *amx, cell address) { return address > 0 && !(address & 3) && (ucell)address < codeSize(amx); }
static ucell code(AMX *amx, cell address) { return isCode(amx, address) || !address ? *(ucell *)(amx->base + header(amx)->cod + address) : 0; }

// Calls found(address, opcode) for every instruction in code that uses these opcodes.
template <class Found> static void instructions(const unsigned char *code, const ucell *opcodes, ucell from, ucell to, Found found) {
	std::map<ucell, int> known;
	for (int i = 0; i < OPCODES; i++) known[opcodes[i]] = i;
	while (from < to) {
		auto op = known.find(*(const ucell *)(code + from));
		if (op == known.end()) { from += 4; continue; } // not from the compiler, try the next cell
		found(from, op->second);
		from += op->second == CASETBL ? from + 8 <= to ? 12 + *(const ucell *)(code + from + 4) * 8 : 4 : 4 + (OPERANDS[op->second] - '0') * 4;
	}
}
static void readCode(Script &s, const unsigned char *code, const ucell *opcodes) {
	const ucell size = codeSize(s.amx);
	s.functions.clear();
	s.natives.clear();
	instructions(code, opcodes, 0, size, [&](ucell at, int op) {
		if (op == PROC_) s.functions.push_back(at);
		if (op == SYSREQ_C && at + 8 <= size) s.natives.push_back({ at + 8, *(const int *)(code + at + 4) });
		if (op == SYSREQ_N && at + 12 <= size) s.natives.push_back({ at + 12, *(const int *)(code + at + 4) });
	});
}
static ucell functionAt(Script &s, ucell address) {
	auto next = std::upper_bound(s.functions.begin(), s.functions.end(), address);
	return next == s.functions.begin() ? 0 : next[-1];
}
static ucell functionEnd(Script &s, ucell start) {
	auto next = std::upper_bound(s.functions.begin(), s.functions.end(), start);
	return next == s.functions.end() ? codeSize(s.amx) : *next;
}

static void readDebug(Script &s) {
	const char *p = s.debug.data(), *end = p + s.debug.size();
	auto text = [&](const char *name) -> const char * { // the end of the name, or null
		const char *zero = name < end ? (const char *)memchr(name, 0, end - name) : nullptr;
		return zero ? zero + 1 : nullptr;
	};
	const DebugHeader &h = *(const DebugHeader *)p;
	p += sizeof h;
	for (int i = 0; i < h.files && p; i++) {
		if (p + 4 > end) return;
		s.files.push_back({ *(const ucell *)p, p + 4 });
		p = text(p + 4);
	}
	if (!p) return;
	s.lines = (const DebugLine *)p;
	auto lineAt = [&](size_t i) { return (const char *)&s.lines[i + 1] <= end ? s.lines[i].address : 0; };
	// The count has only 16 bits. The addresses go up, so they tell whether there are more.
	s.lineCount = h.lines;
	while (s.lineCount && lineAt(s.lineCount) > lineAt(s.lineCount - 1) && lineAt(s.lineCount + 65535)) s.lineCount += 65536;
	p = (const char *)&s.lines[s.lineCount];
	if (p > end) { s.lineCount = 0; return; }
	for (int i = 0; i < h.symbols; i++) {
		const DebugSymbol *symbol = (const DebugSymbol *)p;
		if (p + sizeof *symbol > end || !(p = text(symbol->name)) || symbol->dims < 0) return;
		p += symbol->dims * 6;
		s.symbols.push_back(symbol);
	}
	for (int i = 0; i < h.tags && p && p + 2 < end; i++) {
		s.tags[*(const short *)p] = p + 2;
		p = text(p + 2);
	}
}

// The server doesn't say which file a script came from, so look for the .amx with the same contents. Nothing in the script has
// run at this point, so its variables are still as in the file.
static bool readFile(Script &s, const std::filesystem::path &path) {
	FILE *f = fopen(path.string().c_str(), "rb");
	if (!f) return false;
	const AMX_HEADER &h = *header(s.amx);
	std::vector<char> file;
	AMX_HEADER other;
	bool same = fread(&other, sizeof other, 1, f) == 1 && other.magic == h.magic && other.cod == h.cod && other.dat == h.dat && other.hea == h.hea &&
		other.stp == h.stp && other.cip == h.cip && other.publics == h.publics && other.natives == h.natives &&
		other.libraries == h.libraries && other.nametable == h.nametable && other.size >= h.cod;
	if (same) {
		std::error_code error;
		file.resize((size_t)std::filesystem::file_size(path, error));
		rewind(f);
		same = !error && fread(file.data(), 1, file.size(), f) == file.size() && file.size() >= (size_t)other.size;
	}
	fclose(f);
	if (same && (other.flags & AMX_FLAG_COMPACT)) { // the opposite of compact() in hollow.py
		std::vector<ucell> cells;
		const char *p = &file[h.cod], *end = &file[other.size];
		while (p < end) {
			ucell c = *p & 0x40 ? ~0u : 0;
			do c = c << 7 | (*p & 0x7F); while (*p++ & 0x80 && p < end);
			cells.push_back(c);
		}
		std::vector<char> plain(file.begin(), file.begin() + h.cod);
		plain.insert(plain.end(), (const char *)cells.data(), (const char *)(cells.data() + cells.size()));
		same = plain.size() == (size_t)h.hea;
		plain.insert(plain.end(), file.begin() + other.size, file.end());
		file.swap(plain);
		other.size = h.hea;
	}
	if (!same || memcmp(&file[h.publics], s.amx->base + h.publics, h.natives - h.publics) ||
		memcmp(&file[h.nametable], s.amx->base + h.nametable, h.cod - h.nametable)) return false;
	if (memcmp(&file[h.dat], data(s.amx), h.hea - h.dat)) return false;
	s.name = path.stem().string();
	ucell plain[OPCODES];
	for (int i = 0; i < OPCODES; i++) plain[i] = i;
	readCode(s, (const unsigned char *)&file[h.cod], plain); // with --embed most of the code is only in this file
	const DebugHeader *debug = (const DebugHeader *)&file[other.size];
	if ((other.flags & AMX_FLAG_DEBUG) && file.size() >= other.size + sizeof *debug && debug->magic == 0xF1EF) {
		s.debug.assign(file.begin() + other.size, file.end());
		readDebug(s);
	}
	return true;
}
static void identify(Script &s) {
	std::vector<std::filesystem::path> paths;
	IConfig &config = g_core->getConfig();
	for (const char *key : { "pawn.main_scripts", "pawn.side_scripts" }) { // first the ones in use, for copies under other names
		std::vector<StringView> names(config.getStringsCount(key));
		config.getStrings(key, Span<StringView>(names.data(), names.size()));
		for (StringView name : names) {
			std::string file(name.data(), name.size());
			file = file.substr(0, file.find(' ')); // "gamemode 1"
			if (file.size() < 4 || file.compare(file.size() - 4, 4, ".amx")) file += ".amx";
			paths.push_back(file);
			paths.push_back("gamemodes/" + file);
		}
	}
	for (const char *folder : { "gamemodes", "filterscripts" }) {
		std::error_code error;
		std::vector<std::filesystem::path> found;
		for (const auto &entry : std::filesystem::directory_iterator(folder, error)) if (entry.path().extension() == ".amx") found.push_back(entry.path());
		std::sort(found.begin(), found.end());
		paths.insert(paths.end(), found.begin(), found.end());
	}
	for (const auto &path : paths) if (readFile(s, path)) return;
}

// ---- Modules: which .so or .dll an address is in ----

static std::string moduleAt(void *address, uintptr_t *offset = nullptr, std::string *symbol = nullptr) {
#ifdef _WIN32
	HMODULE module;
	char path[MAX_PATH];
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)address, &module) ||
		!GetModuleFileNameA(module, path, MAX_PATH)) return "";
	if (offset) *offset = (uintptr_t)address - (uintptr_t)module;
	return path;
#else
	Dl_info info;
	if (!dladdr(address, &info) || !info.dli_fname) return "";
	if (offset) *offset = (uintptr_t)address - (uintptr_t)info.dli_fbase;
	if (symbol && info.dli_sname) *symbol = info.dli_sname;
	return info.dli_fname;
#endif
}
static std::string fileName(const std::string &path) { return path.substr(path.find_last_of("/\\") + 1); }
// The compiled script that runs this one, or nothing: it answers the script's native calls.
static std::string compiledFile(AMX *amx) {
	const std::string path = moduleAt((void *)amx->callback);
	const std::string folder = path.substr(0, path.find_last_of("/\\") + 1);
	return folder.size() > 8 && !folder.compare(folder.size() - 8, 7, "scripts") ? path : "";
}
static const std::string &nameOf(Script &s) {
	if (s.name.empty()) { // --embed without the .amx on the server: the compiled file has the name
		s.name = fileName(compiledFile(s.amx));
		s.name = s.name.substr(0, s.name.rfind('.'));
	}
	static const std::string unknown = "a script";
	return s.name.empty() ? unknown : s.name;
}

// ---- Describing a place in a script ----

static const char *nameAt(AMX *amx, int table, int next, int index) { // of a public or native function
	const AMX_HEADER &h = *header(amx);
	if (index < 0 || !h.defsize || index >= (next - table) / h.defsize) return nullptr;
	const AMX_FUNCSTUBNT *entry = (const AMX_FUNCSTUBNT *)(amx->base + table + index * h.defsize);
	return h.defsize == sizeof *entry ? (const char *)amx->base + entry->nameofs : ((const AMX_FUNCSTUB *)entry)->name;
}
static std::string callback(AMX *amx, int index) {
	if (index == AMX_EXEC_MAIN) return "main";
	const char *name = nameAt(amx, header(amx)->publics, header(amx)->natives, index);
	return name ? name : index == AMX_EXEC_CONT ? "a function that had paused" : "unknown";
}
// The native that was called right before this address.
static std::string nativeBefore(Script &s, cell cip) {
	auto call = std::lower_bound(s.natives.begin(), s.natives.end(), std::make_pair((ucell)cip, -1));
	if (call == s.natives.end() || call->first != (ucell)cip) return "";
	const char *name = nameAt(s.amx, header(s.amx)->natives, header(s.amx)->libraries, call->second);
	return name ? name : "";
}
static int lineAt(Script &s, ucell address) {
	auto next = std::upper_bound(s.lines, s.lines + s.lineCount, address, [](ucell a, const DebugLine &l) { return a < l.address; });
	return next == s.lines ? 0 : next[-1].line + 1;
}
static std::string placeIn(Script &s, ucell function) { // the lines of a whole function: "hud.inc:205-210"
	int first = 0, last = 0;
	const char *file = "";
	for (auto &f : s.files) if (f.first < functionEnd(s, function)) file = f.second;
	for (size_t i = 0; i < s.lineCount; i++) {
		if (s.lines[i].address < function || s.lines[i].address >= functionEnd(s, function)) continue;
		const int line = s.lines[i].line + 1;
		first = first ? std::min(first, line) : line;
		last = std::max(last, line);
	}
	if (!first) return "";
	return fileName(file) + ":" + std::to_string(first) + (first < last ? "-" + std::to_string(last) + ", exact line not known" : "");
}
static std::string placeAt(Script &s, ucell address) { // "hud.inc:210", or nothing
	const char *file = nullptr;
	for (auto &f : s.files) if (f.first <= address) file = f.second;
	const int line = s.lineCount ? lineAt(s, address) : 0;
	return file && line ? fileName(file) + ":" + std::to_string(line) : "";
}

static ucell sizeOf(const DebugSymbol &v) { return *(const ucell *)(v.name + strlen(v.name) + 3); } // of an array with one dimension
static std::string valueOf(Script &s, const DebugSymbol &v, cell frm) {
	AMX *amx = s.amx;
	char text[64];
	cell at = frm + v.address;
	if (!isMemory(amx, at)) return "?";
	if (v.ident == REFERENCE || v.ident == REFARRAY) {
		at = memory(amx, at);
		if (!isMemory(amx, at)) return "?";
	}
	if (v.ident == ARRAY || v.ident == REFARRAY) { // shown if it is text
		if (v.dims > 1) return "[...]";
		const ucell size = v.dims == 1 ? sizeOf(v) : 0; // 0: not known
		auto numbers = [&] {
			std::string list = "{";
			for (ucell i = 0; i < size && i < 8 && isMemory(amx, at + i * 4); i++) list += (i ? ", " : "") + std::to_string((int)memory(amx, at + i * 4));
			return size ? list + (size > 8 ? ", ...}" : "}") : "[...]";
		};
		std::string result = "\"";
		const bool packed = (ucell)memory(amx, at) > 0xFFFFFF;
		for (int i = 0; i < 80; i++) {
			const cell from = packed ? at + (i & ~3) : at + i * 4;
			if (!isMemory(amx, from)) break;
			const ucell c = packed ? (ucell)memory(amx, from) >> (24 - (i & 3) * 8) & 255 : memory(amx, from);
			if (!i && !c) // an empty text, unless there are numbers after it
				for (ucell j = 1; j < size && isMemory(amx, at + j * 4); j++) if (memory(amx, at + j * 4)) return numbers();
			if (!c) return result + "\"";
			if (c < 32 || c > 255 || c == 127) return numbers();
			result += (char)c;
		}
		return result + "...\"";
	}
	const cell value = memory(amx, at);
	auto tag = s.tags.find(v.tag);
	if (tag != s.tags.end() && !strcmp(tag->second, "Float")) snprintf(text, sizeof text, "%f", amx_ctof(value));
	else if (tag != s.tags.end() && !strcmp(tag->second, "bool") && (value & ~1) == 0) return value ? "true" : "false";
	else snprintf(text, sizeof text, "%d", (int)value);
	return text;
}
// "name=value, ..." of the arguments, or of the other variables that exist at this address.
static std::string values(Script &s, ucell start, ucell address, cell frm, bool arguments) {
	std::vector<const DebugSymbol *> found;
	auto next = std::upper_bound(s.lines, s.lines + s.lineCount, address, [](ucell a, const DebugLine &l) { return a < l.address; });
	// Compiled code reports an error through the interpreter, see hand_over in plugin.cpp. For that it writes over three cells.
	const bool lost = !arguments && isMemory(s.amx, frm - 12) && memory(s.amx, frm - 12) == frm && !memory(s.amx, frm - 4) &&
		(ucell)memory(s.amx, frm - 8) == address - 4;
	const ucell statement = next == s.lines ? 0 : next[-1].address;
	for (const DebugSymbol *v : s.symbols) {
		if (v->ident < VARIABLE || v->ident > REFARRAY || v->vclass != 1 || (v->address > 0) != arguments) continue;
		if (v->start < start || v->start > address || v->end <= address) continue;
		if (!arguments && lost && v->address + cell(v->ident == ARRAY && v->dims == 1 ? sizeOf(*v) * 4 : 4) > -12) continue;
		if (!arguments && v->start > statement) continue; // this statement is the one that creates it, so it has no value yet
		found.push_back(v);
	}
	std::stable_sort(found.begin(), found.end(), [&](const DebugSymbol *a, const DebugSymbol *b) { return arguments ? a->address < b->address : a->address > b->address; });
	std::string result;
	for (const DebugSymbol *v : found) result += (result.empty() ? "" : ", ") + std::string(v->name) + "=" + valueOf(s, *v, frm);
	return result;
}

// ---- The functions that were running ----

struct Frame { ucell address; cell frm; }; // the instruction's last cell, and the function's stack frame or 0
typedef std::vector<Frame> Trace;

static ucell target(AMX *amx, cell back) { // the function that the call before this address goes to
	const ucell to = code(amx, back - 4), start = (ucell)(uintptr_t)(amx->base + header(amx)->cod);
	return to < codeSize(amx) ? to : to - start; // the server turns these into real addresses while it loads the script
}
static ucell publicAddress(AMX *amx, int index) {
	return index < 0 ? header(amx)->cip : ((const AMX_FUNCSTUBNT *)(amx->base + header(amx)->publics + index * header(amx)->defsize))->address;
}
static bool isCall(AMX *amx, cell back) {
	const ucell op = code(amx, back - 8);
	return op == g_opcodes[CALL] || (op == g_opcodes[HALT] && code(amx, back - 4) == HOLLOW);
}
static bool isStub(AMX *amx, cell back) { return isCode(amx, back) && code(amx, back + 4) == STUB_RETURN; }
// From a function to the one that was started by the server, or by compiled code. False if that is not where the frames lead.
template <class Frames> static bool follow(const Running &r, ucell address, cell frm, Frames &trace) {
	AMX *amx = r.amx;
	for (;;) { // ends, because every frame is above the one before
		if (!isMemory(amx, frm) || !isMemory(amx, frm + 8)) return false;
		trace.push_back({ address, frm });
		const cell next = memory(amx, frm), back = memory(amx, frm + 4);
		if (!back) return r.index == AMX_EXEC_CONT || frm == r.stk - 12;
		if (isStub(amx, back)) return r.index == AMX_EXEC_CONT && frm == r.stk - 4;
		if (!isCode(amx, back) || !isCall(amx, back) || next <= frm) return false;
		address = back - 4;
		frm = next;
	}
	return false;
}

// The registers that the interpreter left on the C stack. Offsets in cells, from the top of the copy.
enum { LEFTOVER = 96 };
static ucell g_leftover[LEFTOVER];
// The interpreter can start its variables at a multiple of 16, so the distance to them depends on where the stack is.
struct Places { int pri[4] = { -1, -1, -1, -1 }, frm[4] = { -1, -1, -1, -1 }; };
static Places g_places; // where they are in g_leftover, for each of the ways
static int g_way;       // of what is in g_leftover now
static int way(volatile ucell *top) { return (uintptr_t)top >> 2 & 3; }
// Reads below the stack pointer on purpose. Its own frame is far smaller than amx_Exec's, whose variables are at the other end.
NOINLINE static void copyLeftover(volatile ucell *top) {
	for (int i = 0; i < LEFTOVER; i++) g_leftover[i] = top[-1 - i];
	g_way = way(top);
}
// All calls of the original go through here, so that the distance to its variables is always the same.
NOINLINE static int run(AMX *amx, cell *result, int index) {
	volatile ucell top = 0;
	g_running.load(std::memory_order_relaxed)->top = &top;
	const int error = g_exec(amx, result, index);
	if (UNLIKELY(error && error != AMX_ERR_SLEEP)) copyLeftover(&top);
	return error;
}

static bool fails(int error) { return error != AMX_ERR_NONE && error != AMX_ERR_SLEEP; }

struct Problem {
	int error;
	cell cip;      // right after the instruction, if that is known
	bool exact;    // whether trace[0].address is the instruction
	bool complete; // whether the trace goes all the way to the callback
	bool hasIndex;
	cell index;    // of the array
	Trace trace;
};
static Problem examine(Script &s, const Running &r, int error) {
	AMX *amx = r.amx;
	Problem p = { error, 0, false, false, false, 0, {} };
	// A failed index check always leaves its own address, but nothing about the function's frame.
	const bool index = error == AMX_ERR_BOUNDS && amx->error != error && code(amx, amx->cip - 8) == g_opcodes[BOUNDS];
	const cell cip = p.cip = index ? cell(amx->cip) : r.place().first, frm = r.place().second;
	const cell left = g_places.frm[g_way] < 0 ? 0 : (cell)g_leftover[g_places.frm[g_way]];
	const bool halted = code(amx, cip - 8) == g_opcodes[HALT] && code(amx, cip - 4) == (ucell)error; // also how compiled code reports
	const bool native = amx->error == error && !nativeBefore(s, cip).empty();
	if (halted || native) {
		p.exact = true;
		p.complete = follow(r, cip - 4, frm, p.trace);
	} else if (index) {
		p.exact = true;
		const ucell address = cip - 4, start = functionAt(s, address);
		auto fits = [&](cell frm) { // whether this is the frame of the function that failed
			Trace trace;
			if (!isMemory(amx, frm) || !follow(r, address, frm, trace)) return false;
			const cell back = memory(amx, frm + 4);
			ucell to = start;
			if (isCode(amx, back) && code(amx, back - 8) == g_opcodes[CALL]) to = target(amx, back);
			else if (!back && r.index >= AMX_EXEC_MAIN) to = publicAddress(amx, r.index);
			if (to != start && code(amx, to) == g_opcodes[PROC_]) return false; // else it picks a version for the current state
			p.trace.swap(trace);
			return true;
		};
		if (fits(left)) {
			p.complete = true;
			p.hasIndex = g_places.pri[g_way] >= 0;
			if (p.hasIndex) p.index = (cell)g_leftover[g_places.pri[g_way]];
		} else { // something else ran in between: look for it on the script's stack, and only believe it if there is just one
			Trace found;
			int count = 0;
			for (cell frm = r.stk - 4; frm > amx->hea && count < 2; frm -= 4)
				if (fits(frm)) { count++; found.swap(p.trace); }
			p.complete = count == 1;
			p.trace.swap(found);
		}
		if (!p.complete) p.trace.assign(1, { address, 0 });
	} else if (isMemory(amx, left)) { // the interpreter doesn't say where, but the function is known
		Trace trace;
		if (follow(r, 0, left, trace)) {
			const cell back = memory(amx, left + 4);
			const ucell start = isStub(amx, back) ? r.cip : back ? target(amx, back) : r.index >= AMX_EXEC_MAIN ? publicAddress(amx, r.index) : 0;
			trace[0].address = start;
			p.trace.swap(trace);
			p.complete = true;
			if (error == AMX_ERR_DIVIDE) { // often there is only one division it can be
				std::map<int, ucell> lines;
				instructions(amx->base + header(amx)->cod, g_opcodes, start, functionEnd(s, start), [&](ucell at, int op) {
					if (op == SDIV || op == SDIV_ALT || op == UDIV || op == UDIV_ALT) lines[lineAt(s, at)] = at;
				});
				if (lines.size() == 1) { p.trace[0].address = lines.begin()->second; p.exact = true; }
			}
		}
	}
	return p;
}

static const char *explain(int error) {
	switch (error) {
	case AMX_ERR_EXIT: return "the script stopped itself";
	case AMX_ERR_ASSERT: return "an assertion failed";
	case AMX_ERR_STACKERR: return "out of stack memory (a function that keeps calling itself, or arrays too large for #pragma dynamic)";
	case AMX_ERR_BOUNDS: return "array index out of bounds";
	case AMX_ERR_MEMACCESS: return "invalid memory access";
	case AMX_ERR_INVINSTR: return "invalid instruction";
	case AMX_ERR_STACKLOW: return "stack underflow";
	case AMX_ERR_HEAPLOW: return "heap underflow";
	case AMX_ERR_CALLBACK: return "the script can't call natives";
	case AMX_ERR_NATIVE: return "a native function failed";
	case AMX_ERR_DIVIDE: return "division by zero";
	case AMX_ERR_INVSTATE: return "function not available in the current state";
	case AMX_ERR_NOTFOUND: return "the script uses natives that no plugin or component provides";
	case AMX_ERR_INDEX: return "no such callback";
	default: { static char text[32]; snprintf(text, sizeof text, "error %d", error); return text; }
	}
}

// One line per function, as it is now: the script's stack can be overwritten before it is printed. Empty without debug
// information, addresses would not help anybody.
static Lines describe(Script &s, const Trace &trace, bool exact) {
	const size_t SHOWN = 12; // at each end
	Lines lines;
	if (s.debug.empty()) return lines;
	for (size_t i = 0; i < trace.size(); i++) {
		if (trace.size() > SHOWN * 2 && i == SHOWN) {
			i = trace.size() - SHOWN;
			lines.push_back("... " + std::to_string(i - SHOWN) + " more ...");
		}
		const Frame &f = trace[i];
		const ucell start = functionAt(s, f.address);
		const char *name = nullptr;
		for (const DebugSymbol *v : s.symbols) if (v->ident == FUNCTION && v->start <= f.address && v->end > f.address) name = v->name;
		std::string line = name ? name : "a function";
		if (f.frm) line += " (" + values(s, start, f.address, f.frm, true) + ")";
		const std::string place = !i && !exact ? placeIn(s, start) : placeAt(s, f.address);
		if (!place.empty()) line += " at " + place;
		const std::string locals = !i && exact && f.frm ? values(s, start, f.address, f.frm, false) : "";
		if (!locals.empty()) line += "\n     " + locals;
		lines.push_back(line);
	}
	return lines;
}
static int print(const Lines &lines, int number) {
	for (const std::string &line : lines) {
		if (line[0] == '.') { logLine("  %s", line.c_str()); continue; }
		const size_t end = line.find('\n');
		logLine("  #%d %s", number++, line.substr(0, end).c_str());
		if (end != std::string::npos) logLine("%s", line.c_str() + end + 1);
	}
	return number;
}

// Everything that waits for this callback: natives such as CallLocalFunction, and the functions that called those.
static void printOuter(const Running &inner, int number) {
	std::map<AMX *, std::pair<cell, cell>> state; // where each script is: as it was when the last callback in it started
	state[inner.amx] = { inner.cip, inner.frm };
	for (const Running *r = inner.outer; r; r = r->outer) {
		Script *s = find(r->amx);
		if (!s) return;
		auto now = state.insert({ r->amx, r->place() }).first->second;
		Trace trace;
		const std::string native = nativeBefore(*s, now.first);
		const bool good = now.first && follow(*r, now.first - 4, now.second, trace);
		if (!isStub(r->amx, memory(r->amx, r->stk))) {
			logLine("  Called by %s%s%s in %s", native.c_str(), native.empty() ? "" : ", from ", callback(r->amx, r->index).c_str(), nameOf(*s).c_str());
			if (good) number = print(describe(*s, trace, true), number);
		}
		state[r->amx] = { r->cip, r->frm };
	}
}

// ---- For scripts written for the crashdetect plugin ----

// OnRuntimeError and the functions of its crashdetect.inc. Scripts can read these texts, so they are laid out like the plugin's.

static std::string address(ucell value) {
	char text[16];
	snprintf(text, sizeof text, "%08x", (unsigned)value);
	return text;
}
// "Float:health=1.500000, name[]=@000000f4 \"Bob\"", or only the numbers without debug information.
static std::string argumentsOf(Script &s, const Frame &f, ucell start) {
	AMX *amx = s.amx;
	std::string result;
	if (!isMemory(amx, f.frm) || !isMemory(amx, f.frm + 8)) return result;
	const cell count = memory(amx, f.frm + 8) / 4;
	for (cell i = 0; i < count && i < 32 && isMemory(amx, f.frm + 12 + i * 4); i++) {
		const cell value = memory(amx, f.frm + 12 + i * 4);
		if (i) result += ", ";
		const DebugSymbol *v = nullptr;
		for (const DebugSymbol *a : s.symbols)
			if (a->vclass == 1 && a->address == 12 + i * 4 && a->ident <= REFARRAY && a->start >= start && a->start <= f.address && a->end > f.address) v = a;
		if (!v) { result += std::to_string((int)value); continue; }
		const bool reference = v->ident == REFERENCE, array = v->ident == ARRAY || v->ident == REFARRAY;
		auto tag = s.tags.find(v->tag);
		if (reference) result += "&";
		if (v->tag && tag != s.tags.end() && strcmp(tag->second, "_")) result += std::string(tag->second) + ":";
		result += std::string(v->name) + (array ? "[]=" : "=");
		if (reference || array) result += "@" + address(value) + " ";
		result += valueOf(s, *v, f.frm);
	}
	return result;
}
// "0000032c in public OnPlayerConnect (playerid=0) at gamemode.pwn:12" for each function.
// The address is the instruction that failed, or where a call returns to.
static void addFrames(Script &s, const Trace &trace, bool exact, bool failed, Lines &lines) {
	const size_t SHOWN = 12; // at each end
	for (size_t i = 0; i < trace.size(); i++) {
		if (trace.size() > SHOWN * 2 && i == SHOWN) {
			i = trace.size() - SHOWN;
			lines.push_back("... " + std::to_string(i - SHOWN) + " more ...");
		}
		const Frame &f = trace[i];
		const ucell start = functionAt(s, f.address);
		const char *name = nullptr;
		bool isPublic = false;
		for (int k = 0; const char *entry = nameAt(s.amx, header(s.amx)->publics, header(s.amx)->natives, k); k++)
			if (publicAddress(s.amx, k) == start) { name = entry; isPublic = true; }
		for (const DebugSymbol *v : s.symbols) if (v->ident == FUNCTION && v->start <= f.address && v->end > f.address) name = v->name;
		const std::string place = !i && !exact ? placeIn(s, start) : placeAt(s, f.address);
		const ucell before = code(s.amx, f.address - 4);
		const ucell shown = i || !failed ? f.address + 4 : before == g_opcodes[BOUNDS] || before == g_opcodes[HALT] ? f.address - 4 : f.address;
		lines.push_back(address(shown) + " in " + (isPublic ? "public " : "") + (name ? name : "??") + " (" + argumentsOf(s, f, start) + ")" +
			(place.empty() ? " in " + nameOf(s) + ".amx" : " at " + place));
	}
}
static void addNative(Script &s, cell cip, Lines &lines) {
	auto call = std::lower_bound(s.natives.begin(), s.natives.end(), std::make_pair((ucell)cip, -1));
	const std::string name = nativeBefore(s, cip);
	if (name.empty()) return;
	const std::string module = moduleAt((void *)(uintptr_t)((const AMX_FUNCSTUBNT *)(s.amx->base + header(s.amx)->natives + call->second * header(s.amx)->defsize))->address);
	lines.push_back("native " + name + " ()" + (module.empty() ? "" : " in " + fileName(module)));
}
// Everything that is running, from the native that asks to the outermost callback.
static Lines backtraceNow() {
	Lines lines;
	std::map<AMX *, std::pair<cell, cell>> state; // see printOuter()
	const Running *inner = nullptr;
	for (const Running *r = g_running.load(); r; inner = r, r = r->outer) {
		Script *s = find(r->amx);
		if (!s) break;
		if (r->failed) lines.insert(lines.end(), r->failed->begin(), r->failed->end());
		else {
			auto now = state.insert({ r->amx, r->place() }).first->second;
			Trace trace;
			bool exact = true;
			ucell at = now.first - 4;
			if (inner && inner->amx == r->amx && inner->index == AMX_EXEC_CONT && isMemory(r->amx, inner->stk) && isStub(r->amx, memory(r->amx, inner->stk))) {
				// Compiled code called a Pawn function. It doesn't say from which line.
				exact = false;
				const cell back = isMemory(r->amx, now.second + 4) ? memory(r->amx, now.second + 4) : 0;
				at = back && isCode(r->amx, back) ? target(r->amx, back) : r->index >= AMX_EXEC_MAIN ? publicAddress(r->amx, r->index) : 0;
			} else addNative(*s, now.first, lines);
			if (now.first && follow(*r, at, now.second, trace)) addFrames(*s, trace, exact, false, lines);
		}
		state[r->amx] = { r->cip, r->frm };
	}
	return lines;
}
static Lines numbered(const char *title, const Lines &frames) {
	Lines lines{ title };
	int number = 0;
	for (const std::string &frame : frames) lines.push_back(frame[0] == '.' ? frame : "#" + std::to_string(number++) + " " + frame);
	return lines;
}
static Lines scriptBacktrace() { return numbered("AMX backtrace:", backtraceNow()); }
NOINLINE static Lines serverBacktrace() { // of the server itself: which of its functions and plugins led to this native
	Lines frames;
	void *stack[48];
#ifdef _WIN32
	const int count = CaptureStackBackTrace(0, 48, stack, nullptr);
#else
	const int count = backtrace(stack, 48);
#endif
	const std::string own = moduleAt((void *)serverBacktrace);
	for (int i = 0; i < count; i++) {
		uintptr_t offset = 0;
		std::string symbol, module = moduleAt(stack[i], &offset, &symbol);
		if (frames.empty() && module == own) continue;
		frames.push_back(address((ucell)(uintptr_t)stack[i]) + " in " + (symbol.empty() ? "??" : symbol) + " () in " + (module.empty() ? "unknown code" : fileName(module) + "+0x" + address(offset)));
	}
	return numbered("Native backtrace:", frames);
}

static cell giveText(AMX *amx, const cell *params, const Lines &lines) {
	std::string text;
	for (const std::string &line : lines) text += (text.empty() ? "" : "\n") + line;
	const cell to = params[1], size = params[0] >= 8 ? params[2] : 0;
	if (lines.size() < 2 || size <= 0 || !isMemory(amx, to) || size > (amx->stp - to) / 4) return 0;
	cell i = 0;
	for (; i < size - 1 && i < (cell)text.size(); i++) *(cell *)(data(amx) + to + i * 4) = (unsigned char)text[i];
	*(cell *)(data(amx) + to + i * 4) = 0;
	return 1;
}
static cell giveLog(const Lines &lines) {
	for (const std::string &line : lines) logLine("%s", line.c_str());
	return 1;
}
static cell AMX_NATIVE_CALL printBacktrace(AMX *, const cell *) { return giveLog(scriptBacktrace()); }
static cell AMX_NATIVE_CALL printNativeBacktrace(AMX *, const cell *) { return giveLog(serverBacktrace()); }
static cell AMX_NATIVE_CALL getBacktrace(AMX *amx, const cell *params) { return giveText(amx, params, scriptBacktrace()); }
static cell AMX_NATIVE_CALL getNativeBacktrace(AMX *amx, const cell *params) { return giveText(amx, params, serverBacktrace()); }
static const AMX_NATIVE_INFO NATIVES[] = {
	{ "PrintBacktrace", (AMX_NATIVE)printBacktrace }, { "PrintNativeBacktrace", (AMX_NATIVE)printNativeBacktrace },
	{ "GetBacktrace", (AMX_NATIVE)getBacktrace }, { "GetNativeBacktrace", (AMX_NATIVE)getNativeBacktrace },
	{ "PrintAmxBacktrace", (AMX_NATIVE)printBacktrace }, { "GetAmxBacktrace", (AMX_NATIVE)getBacktrace }, // older names
};

static ExecFn g_server; // amx_Exec with everything that is hooked into it
// Runs the script's OnRuntimeError(code, &bool:suppress). Returns whether the script wants the report left out.
static bool suppressed(Running &r, const Script &s, int error, const Lines &running) {
	static bool busy; // not for an error in OnRuntimeError itself
	AMX *amx = r.amx;
	// The error ended the callback, so its part of the script's stack is free again. Even after endless recursion there is room.
	if (busy || s.onError < 0 || error == AMX_ERR_NOTFOUND || error == AMX_ERR_INDEX || !isMemory(amx, amx->hea) || amx->stk - amx->hea < 256) return false;
	const AMX before = *amx;
	const cell suppress = amx->hea;
	amx->hea += 4;
	*(cell *)(data(amx) + suppress) = 0;
	*(cell *)(data(amx) + (amx->stk -= 4)) = suppress;
	*(cell *)(data(amx) + (amx->stk -= 4)) = error;
	amx->paramcount = 2;
	amx->error = AMX_ERR_NONE;
	cell result = 0;
	busy = true;
	r.failed = &running;
	g_server(amx, &result, s.onError);
	r.failed = nullptr;
	busy = false;
	const bool answer = memory(amx, suppress) != 0;
	amx->cip = before.cip; amx->frm = before.frm; amx->hea = before.hea; amx->stk = before.stk;
	amx->pri = before.pri; amx->alt = before.alt; amx->error = before.error; amx->paramcount = before.paramcount;
	amx->reset_stk = before.reset_stk; amx->reset_hea = before.reset_hea;
	return answer;
}
// IsCrashDetectPresent and others ask the interpreter with "lctrl 255" and "lctrl 254", which only the plugin's own one answers.
// So put the answer there instead. This is before the loader copies the code, so it doesn't count as changed by a library.
static void answerQuestions(AMX *amx, ucell flags, ucell microseconds) {
	unsigned char *base = amx->base + header(amx)->cod;
	instructions(base, g_opcodes, 0, codeSize(amx), [&](ucell at, int op) {
		ucell *c = (ucell *)(base + at);
		if (op != LCTRL || at + 8 > codeSize(amx) || (c[1] != 255 && c[1] != 254)) return;
		c[0] = g_opcodes[CONST_PRI];
		c[1] = c[1] == 255 ? flags : microseconds;
	});
}

// An error in a Pawn function that was called by compiled code. It is printed when it reaches the callback.
static struct { AMX *amx; std::string details; Lines lines, running; } g_inner;

NOINLINE static void report(Running &r, int error) {
	Script *s = find(r.amx);
	if (!s || r.index < AMX_EXEC_CONT) return; // some libraries use such numbers for their own calls
	const Problem p = examine(*s, r, error);
	Lines lines = describe(*s, p.trace, p.exact), running;
	if (s->onError >= 0) addFrames(*s, p.trace, p.exact, true, running);
	std::string details;
	if (error == AMX_ERR_BOUNDS && p.exact) {
		const int last = (int)code(r.amx, p.cip - 4);
		if (code(r.amx, p.cip - 8) == g_opcodes[BOUNDS]) details = (p.hasIndex ? "Index " + std::to_string(p.index) + ", but the" : std::string("The")) +
			" array has " + std::to_string(last + 1) + " elements (0 to " + std::to_string(last) + ")";
	}
	if (error == AMX_ERR_NATIVE && p.exact) {
		details = nativeBefore(*s, p.cip);
		if (!details.empty()) details = "Native: " + details;
	}
	if (g_inner.amx == r.amx) { // the same error, now in the compiled function that called it
		lines.insert(lines.begin(), g_inner.lines.begin(), g_inner.lines.end());
		running.insert(running.begin(), g_inner.running.begin(), g_inner.running.end());
		details = g_inner.details;
	}
	g_inner = {};
	if (r.index == AMX_EXEC_CONT && isMemory(r.amx, r.stk) && isStub(r.amx, memory(r.amx, r.stk))) {
		g_inner = { r.amx, details, lines, running };
		return;
	}
	if (suppressed(r, *s, error, running)) return;
	logLine("Error in %s: %s", nameOf(*s).c_str(), explain(error));
	if (!details.empty()) logLine("  %s", details.c_str());
	logLine("  Callback: %s", callback(r.amx, r.index).c_str());
	const int number = print(lines, 0);
	if (r.outer) printOuter(r, number);
}

static int execHook(AMX *amx, cell *result, int index) {
	if (UNLIKELY(thisThread() != g_thread || (amx->flags & AMX_FLAG_BROWSE))) return g_exec(amx, result, index);
	Running r = begin(amx, index, g_running.load(std::memory_order_relaxed));
	g_running.store(&r, std::memory_order_release);
	const int error = run(amx, result, index);
	if (UNLIKELY(fails(error))) report(r, error);
	g_running.store(r.outer, std::memory_order_release);
	end(r);
	return error;
}

// ---- Slow callbacks ----

// Only with "slow_callback_ms" in config.json. Measured with the processor's own counter, which is quicker to read than a clock.
typedef std::chrono::steady_clock Clock;
static struct { AMX *amx; int index; unsigned long long ticks; } g_slowest; // of the callbacks started inside the one that is running
static unsigned long long g_limit, g_firstTicks; // 0: off
static Clock::time_point g_firstTime;
static bool g_reports, g_timing;
static double g_ms;

static double milliseconds(unsigned long long ticks) { // the counter's speed is known better the longer the server runs
	const double passed = std::chrono::duration<double, std::milli>(Clock::now() - g_firstTime).count();
	return ticks * passed / (double)(__rdtsc() - g_firstTicks);
}
static void startClock(double ms) {
	g_ms = ms;
	g_firstTime = Clock::now();
	g_firstTicks = __rdtsc();
	while (Clock::now() - g_firstTime < std::chrono::milliseconds(5)) {}
	g_limit = (unsigned long long)(ms * (double)(__rdtsc() - g_firstTicks) / std::chrono::duration<double, std::milli>(Clock::now() - g_firstTime).count());
	if (!g_limit) g_limit = 1;
}

NOINLINE static void slow(AMX *amx, int index, unsigned long long ticks) {
	struct History { Clock::time_point printed; int count; double worst; };
	static std::map<std::string, History> before;
	Script *s = find(amx);
	const double ms = milliseconds(ticks);
	if (!s || ms < g_ms) return;
	const std::string name = callback(amx, index) + " in " + nameOf(*s);
	const auto now = Clock::now();
	auto known = before.find(name);
	if (known != before.end() && now - known->second.printed < std::chrono::seconds(10)) { // don't fill the log
		known->second.count++;
		known->second.worst = std::max(known->second.worst, ms);
		return;
	}
	logLine("Slow callback: %s took %.1f ms", name.c_str(), ms);
	Script *inner = g_slowest.ticks * 2 >= ticks ? find(g_slowest.amx) : nullptr;
	if (inner) logLine("  %.1f ms of that in %s in %s", milliseconds(g_slowest.ticks), callback(g_slowest.amx, g_slowest.index).c_str(), nameOf(*inner).c_str());
	if (known != before.end() && known->second.count)
		logLine("  It was slow %d more times since the last warning, at most %.1f ms", known->second.count, known->second.worst);
	before[name] = { now, 0, 0 };
}

static int timedHook(AMX *amx, cell *result, int index) {
	if (UNLIKELY(thisThread() != g_thread || (amx->flags & AMX_FLAG_BROWSE))) return g_exec(amx, result, index);
	const bool outermost = !g_timing;
	if (outermost) { g_timing = true; g_slowest.ticks = 0; }
	const unsigned long long start = __rdtsc();
	const int error = g_reports ? execHook(amx, result, index) : g_exec(amx, result, index);
	const unsigned long long ticks = __rdtsc() - start;
	if (outermost) {
		g_timing = false;
		if (UNLIKELY(ticks >= g_limit)) slow(amx, index, ticks);
	} else if (ticks > g_slowest.ticks && index != AMX_EXEC_CONT) g_slowest = { amx, index, ticks }; // that one is no callback, see interpret() in plugin.cpp
	return error;
}

// ---- Setting up ----

static bool makeWritable(void *address) {
#ifdef _WIN32
	DWORD old;
	return VirtualProtect(address, 16, PAGE_EXECUTE_READWRITE, &old) != 0;
#else
	return !mprotect((void *)((size_t)address & ~(size_t)4095), 8192, PROT_READ | PROT_WRITE | PROT_EXEC);
#endif
}
// Sends every call of the function to the hook. Returns the way to call the original, or null if its start looks unfamiliar.
static void *hook(unsigned char *function, void *to) {
	unsigned char *memory;
	size_t length = 0;
	auto jump = [](unsigned char *from, void *target) {
		const int distance = (int)((unsigned char *)target - (from + 5));
		from[0] = 0xE9;
		memcpy(from + 1, &distance, 4);
	};
	if (function[0] == 0xE9) { // a plugin was here before
		int distance;
		memcpy(&distance, function + 1, 4);
		if (!makeWritable(function)) return nullptr;
		jump(function, to);
		return function + 5 + distance;
	}
	while (length < 5) {
		const unsigned char *c = function + length;
		if (c[0] >= 0x50 && c[0] <= 0x57) length += 1;                                      // push register
		else if ((c[0] == 0x89 || c[0] == 0x8B) && c[1] >= 0xC0) length += 2;               // mov register, register
		else if (c[0] == 0x83 && c[1] >= 0xC0) length += 3;                                 // sub esp, small number
		else if (c[0] == 0x81 && c[1] >= 0xC0) length += 6;                                 // sub esp, number
		else return nullptr;
	}
#ifdef _WIN32
	memory = (unsigned char *)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!memory) return nullptr;
#else
	memory = (unsigned char *)mmap(nullptr, 64, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (memory == MAP_FAILED) return nullptr;
#endif
	if (!makeWritable(function)) return nullptr;
	memcpy(memory, function, length);
	jump(memory + length, function + length);
	jump(function, to);
	return memory;
}

static int AMXAPI noNatives(AMX *, cell, cell *, const cell *) { return AMX_ERR_NATIVE; }
// Runs "proc; push.c 0; const.pri X; bounds 1" with known values and looks where the interpreter left them.
// The interpreter also saves the registers of its caller on the stack. So the values to look for may never be in one of those,
// and are only kept inverted, where the compiler has to read them again each time.
NOINLINE static void inverted(volatile cell *to, const volatile cell *from) { *to = ~*from; }
// Calls it with the stack this many cells lower. Not with alloca(), which can round the stack to a multiple of 16 itself, and
// directly before the call, because measure() can do the same.
template <int CELLS> NOINLINE static int runLower(ExecFn run, AMX *amx, cell *result) {
	volatile cell space[CELLS];
	space[0] = 0;
	const int error = run(amx, result, AMX_EXEC_MAIN);
	space[0] = 1;
	return error;
}
template <int CELLS> NOINLINE static void measure(ExecFn run, Places &places) {
	struct { AMX_HEADER h; cell code[10]; cell stack[64]; } program;
	std::vector<int> pri, frm;
	for (int round = 0; round < 3; round++) {
		memset(&program, 0, sizeof program);
		AMX_HEADER &h = program.h;
		h.size = h.stp = sizeof program;
		h.magic = AMX_MAGIC;
		h.defsize = sizeof(AMX_FUNCSTUBNT);
		h.cod = h.publics = h.natives = h.libraries = h.pubvars = h.tags = h.nametable = sizeof h;
		h.dat = h.hea = sizeof h + sizeof program.code;
		h.cip = 8;
		const cell code[] = { (cell)g_opcodes[HALT], 0, (cell)g_opcodes[PROC_], (cell)g_opcodes[PUSH_C], 0, (cell)g_opcodes[CONST_PRI], 0, (cell)g_opcodes[BOUNDS], 1, 0 };
		memcpy(program.code, code, sizeof code);
		const volatile cell hiddenPri = ~(0x5A17C001 + round * 0x01010100);
		inverted(&program.code[6], &hiddenPri);
		AMX amx;
		memset(&amx, 0, sizeof amx);
		amx.base = (unsigned char *)&program;
		amx.callback = noNatives;
		amx.flags = AMX_FLAG_RELOC | AMX_FLAG_NTVREG;
		amx.stp = sizeof program.stack - 4;
		amx.stk = amx.stp - 20 - round * 8;
		const volatile cell hiddenFrm = ~(amx.stk - 12);
		cell result;
		memset(g_leftover, 0, sizeof g_leftover);
		if (runLower<CELLS>(run, &amx, &result) != AMX_ERR_BOUNDS) return;
		auto keep = [&](std::vector<int> &places, const volatile cell &hidden) {
			std::vector<int> now;
			for (int i = 0; i < LEFTOVER; i++)
				if (g_leftover[i] == ~(ucell)hidden && (!round || std::count(places.begin(), places.end(), i))) now.push_back(i);
			places = now;
		};
		keep(pri, hiddenPri);
		keep(frm, hiddenFrm);
	}
	if (!pri.empty()) places.pri[g_way] = pri[0];
	if (!frm.empty()) places.frm[g_way] = frm[0];
}
static void calibrate(ExecFn run, Places &places) {
	places = Places();
	Running nothing = {}, *const before = g_running; // run() writes in it
	g_running = &nothing;
	measure<1>(run, places);
	measure<2>(run, places);
	measure<3>(run, places);
	measure<4>(run, places);
	measure<5>(run, places);
	measure<6>(run, places);
	measure<7>(run, places);
	measure<8>(run, places);
	g_running = before;
}

// ---- What the main thread is doing ----

// For a second thread that looks at the main one: the profile, and the warning about a frozen server. On Linux it looks with a
// signal, but only while a script is running, and not while the main thread is waiting for something, because a signal can end
// that early. On Windows it stops the main thread for a moment.

static int plainHook(AMX *amx, cell *result, int index) { return g_exec(amx, result, index); }

static std::atomic<Running *> g_profiled; // like g_running, but only during a profile
static ExecFn g_notProfiled; // what g_exec was before
static Places g_live; // the same for profiledExec()
static uintptr_t g_stackTop; // of the main thread
static uintptr_t g_execFrom, g_execTo; // the interpreter
static struct { uintptr_t from, to; } g_library[3]; // the C library, which scripts and natives both use

static bool g_alone = true; // without the crashdetect plugin, which is between this and the interpreter
static bool g_measuring; // calibrate() is running
// All calls of the original go through here during a profile.
NOINLINE static int profiledExec(AMX *amx, cell *result, int index) {
	volatile ucell top = 0;
	if (UNLIKELY(thisThread() != g_thread)) return g_notProfiled(amx, result, index);
	Running *outer = g_profiled.load(std::memory_order_relaxed);
	Running r = begin(amx, index, outer);
	r.top = &top;
	g_profiled.store(&r, std::memory_order_release);
	const int error = g_notProfiled(amx, result, index);
	if (UNLIKELY(g_measuring)) copyLeftover(&top);
	g_profiled.store(outer, std::memory_order_release);
	end(r);
	return error;
}
struct Sample {
	enum { IDLE, FUNCTION, NATIVE, UNKNOWN } kind;
	ucell address; // in the function, or after the call of the native
	Script *script;
	int callbacks;
	struct { Script *script; int index; } callback[12]; // from the inside to the outside
	// Only for the warning, and only if they are known:
	Frame frames[24];
	int depth;  // can be more than there is room for
	bool exact; // whether frames[0].address is the instruction, not only the function
};
// Which of the two lists to look at, and where the interpreter's variables are for it.
struct View { const std::atomic<Running *> *running; const Places *places; bool frames; };
static const View PROFILE = { &g_profiled, &g_live, false }, WARNING = { &g_running, &g_places, true };
struct Registers { uintptr_t eip = 0, esp = 0, other[7] = {}; };
// Copies what is running, if there can be one at that place. The profiler's thread can read it while it is changing. The copy may
// then be nonsense, but everything above a running callback is always there to read, so callers only follow these upwards.
static bool copyRunning(const void *p, Running &copy) {
	const uintptr_t at = (uintptr_t)p;
	if (!p || (at & 3) || at > g_stackTop - sizeof copy) return false;
	memcpy(&copy, p, sizeof copy);
	return true;
}

// The compiled function at this place in memory, or null.
static const Script::Compiled *compiledAt(const Script &s, uintptr_t at) {
	const Script::Compiled *first = s.compiled.data(), *last = first + s.compiled.size();
	if (first == last || at < first->from || at >= last[-1].to) return nullptr;
	const Script::Compiled *next = std::upper_bound(first, last, at, [](uintptr_t a, const Script::Compiled &c) { return a < c.from; });
	return next != first && at < next[-1].to ? next - 1 : nullptr;
}
struct FramesOf { // for follow()
	Sample &sample;
	void push_back(Frame f) { if (sample.depth < (int)(sizeof sample.frames / sizeof *sample.frames)) sample.frames[sample.depth] = f; sample.depth++; }
};
static Script *listed(AMX *amx) {
	for (Script *s : g_scripts) if (s->amx == amx) return s;
	return nullptr;
}

// What the main thread is doing: it is stopped at eip, or waiting for something if that is 0. This can run in the middle of
// anything, so it only reads, and uses no memory of its own.
static void look(Sample &sample, const View &view, const Registers &registers) {
	const uintptr_t eip = registers.eip, esp = registers.esp;
	const void *const place = view.running->load(std::memory_order_acquire);
	Running running, outer;
	sample.kind = Sample::IDLE;
	sample.callbacks = sample.depth = 0;
	sample.exact = false;
	if (!copyRunning(place, running)) return;
	const Running *const r = &running;
	Script *s = sample.script = listed(r->amx);
	sample.kind = Sample::UNKNOWN;
	const void *at = place;
	for (Running o = running; sample.callbacks < 12; o = outer) {
		const void *next = o.outer;
		const bool more = next > at && copyRunning(next, outer);
		// compiled code that runs a Pawn function is no callback
		if (!(o.index == AMX_EXEC_CONT && more && outer.amx == o.amx)) sample.callback[sample.callbacks++] = { listed(o.amx), o.index };
		if (!more) break;
		at = next;
	}
	if (!s) return;
	FramesOf frames = { sample };
	auto inNative = [&] {
		const auto at = r->place();
		sample.kind = Sample::NATIVE;
		sample.address = at.first;
		if (!view.frames || !isCode(r->amx, at.first)) return;
		sample.exact = follow(*r, at.first - 4, at.second, frames);
		if (!sample.exact) sample.depth = 0;
	};
	if (!eip) return inNative(); // only natives wait
	if (!r->top) return;
	const bool ready = s->ready.load(std::memory_order_acquire);
	const int liveFrm = view.places->frm[way(r->top)];
	const bool started = liveFrm < 0 || esp <= (uintptr_t)(r->top - 1 - liveFrm); // the interpreter has its variables
	const bool module = ready && eip >= s->moduleFrom && eip < s->moduleTo;
	bool library = false;
	for (auto &l : g_library) library = library || (eip >= l.from && eip < l.to);
	const Script::Compiled *compiled = module ? compiledAt(*s, eip) : nullptr;
	bool interpreter = eip >= g_execFrom && eip < g_execTo;
	// In something small that the script's machine code or the interpreter called, such as memmove? Then the return address is
	// near. An old one from another call can still be there too, so it has to be a call that fits.
	for (uintptr_t at = (esp + 3) & ~3, end = std::min((uintptr_t)place, at + 256); (module || library) && !compiled && !interpreter && at < end; at += 4) {
		const uintptr_t back = *(const uintptr_t *)at;
		const bool toInterpreter = library && back > g_execFrom + 5 && back <= g_execTo;
		const Script::Compiled *to = ready && !toInterpreter ? compiledAt(*s, back - 5) : nullptr;
		if ((!toInterpreter && !to) || *(const unsigned char *)(back - 5) != 0xE8) continue;
		const uintptr_t target = back + *(const int *)(back - 4);
		if (toInterpreter) interpreter = target < g_execFrom || target >= g_execTo;
		else if (module || (target >= s->linksFrom && target < s->linksTo)) compiled = to;
	}
	if (compiled) {
		sample.kind = Sample::FUNCTION;
		sample.address = compiled->address;
	} else if (!started) { // just before the first or after the last instruction
		if (r->index < AMX_EXEC_MAIN) return;
		sample.kind = Sample::FUNCTION;
		sample.address = publicAddress(r->amx, r->index);
	} else if (!interpreter && !module) { // everything else that a script calls is a native
		inNative();
	} else if (liveFrm >= 0) {
		const cell frm = (cell)r->top[-1 - liveFrm];
		if (!isMemory(r->amx, frm) || !follow(*r, 0, frm, frames)) { sample.depth = 0; return; }
		const cell back = memory(r->amx, frm + 4);
		if (isStub(r->amx, back)) sample.address = r->cip; // amx->cip when it started
		else if (back && code(r->amx, back - 8) == g_opcodes[CALL]) sample.address = target(r->amx, back);
		else if (!back && r->index >= AMX_EXEC_MAIN) sample.address = publicAddress(r->amx, r->index);
		else { sample.depth = 0; return; }
		sample.kind = Sample::FUNCTION;
		if (!interpreter || !view.frames) { sample.depth = 0; return; } // in compiled code
		sample.frames[0].address = sample.address;
		const uintptr_t start = (uintptr_t)(r->amx->base + header(r->amx)->cod);
		for (uintptr_t value : registers.other) { // one of them is where the interpreter is in the script
			const uintptr_t at = value - start - 4;
			if ((at & 3) || at < sample.address || at >= codeSize(r->amx) || functionAt(*s, (ucell)at) != sample.address) continue;
			sample.frames[0].address = (ucell)at;
			sample.exact = true;
			break;
		}
	}
}

// Where a loaded .so or .dll starts and ends.
#ifdef _WIN32
static bool moduleRange(void *address, uintptr_t &from, uintptr_t &to) {
	HMODULE module;
	if (!address || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)address, &module)) return false;
	from = (uintptr_t)module;
	to = from + ((const IMAGE_NT_HEADERS *)(from + ((const IMAGE_DOS_HEADER *)from)->e_lfanew))->OptionalHeader.SizeOfImage;
	return true;
}
#else
static bool moduleRange(void *address, uintptr_t &from, uintptr_t &to) {
	uintptr_t range[3] = { (uintptr_t)address };
	const bool found = dl_iterate_phdr([](dl_phdr_info *info, size_t, void *data) {
		uintptr_t *range = (uintptr_t *)data, from = ~(uintptr_t)0, to = 0;
		for (int i = 0; i < info->dlpi_phnum; i++) {
			const auto &h = info->dlpi_phdr[i];
			if (h.p_type != PT_LOAD) continue;
			from = std::min(from, (uintptr_t)(info->dlpi_addr + h.p_vaddr));
			to = std::max(to, (uintptr_t)(info->dlpi_addr + h.p_vaddr + h.p_memsz));
		}
		if (range[0] < from || range[0] >= to) return 0;
		range[1] = from; range[2] = to;
		return 1;
	}, range) != 0;
	from = range[1]; to = range[2];
	return found;
}
#endif

#ifndef _WIN32
// Which machine code belongs to which function: the compiled script's file has a symbol for each one, called f and its address
// in the .amx. Small functions that the compiler built into others have no code of their own.
static void readSymbols(Script &s, const std::string &path, void *inside) {
	uintptr_t offset = 0;
	moduleAt(inside, &offset);
	const unsigned char *base = (const unsigned char *)inside - offset;
	FILE *f = fopen(path.c_str(), "rb");
	if (!f) return;
	std::error_code error;
	std::vector<char> file((size_t)std::filesystem::file_size(path, error));
	const bool complete = !error && fread(file.data(), 1, file.size(), f) == file.size() && file.size() > sizeof(Elf32_Ehdr);
	fclose(f);
	if (!complete) return;
	const Elf32_Ehdr &e = *(const Elf32_Ehdr *)file.data();
	auto within = [&](size_t from, size_t size) { return from <= file.size() && size <= file.size() - from; };
	if (memcmp(e.e_ident, ELFMAG, SELFMAG) || e.e_shentsize != sizeof(Elf32_Shdr) || !within(e.e_shoff, e.e_shnum * sizeof(Elf32_Shdr))) return;
	const Elf32_Shdr *sections = (const Elf32_Shdr *)&file[e.e_shoff];
	const Elf32_Shdr &sectionNames = sections[e.e_shstrndx < e.e_shnum ? e.e_shstrndx : 0];
	for (int i = 0; i < e.e_shnum; i++) { // the file could have been replaced since the server loaded it
		const Elf32_Shdr &h = sections[i];
		if ((h.sh_flags & SHF_EXECINSTR) && h.sh_type == SHT_PROGBITS && (!within(h.sh_offset, h.sh_size) || memcmp(&file[h.sh_offset], base + h.sh_addr, h.sh_size))) return;
		if (!within(sectionNames.sh_offset, sectionNames.sh_size) || h.sh_name + 5 > sectionNames.sh_size || strncmp(&file[sectionNames.sh_offset + h.sh_name], ".plt", 4)) continue;
		const uintptr_t from = (uintptr_t)base + h.sh_addr; // .plt, .plt.got, .plt.sec
		s.linksFrom = s.linksFrom ? std::min(s.linksFrom, from) : from;
		s.linksTo = std::max(s.linksTo, from + h.sh_size);
	}
	for (int i = 0; i < e.e_shnum; i++) {
		const Elf32_Shdr &h = sections[i];
		if (h.sh_type != SHT_SYMTAB || h.sh_link >= e.e_shnum || !within(h.sh_offset, h.sh_size)) continue;
		const Elf32_Shdr &names = sections[h.sh_link];
		if (!within(names.sh_offset, names.sh_size) || !names.sh_size || file[names.sh_offset + names.sh_size - 1]) continue;
		const Elf32_Sym *symbols = (const Elf32_Sym *)&file[h.sh_offset];
		for (size_t n = 0; n < h.sh_size / sizeof *symbols; n++) {
			const Elf32_Sym &symbol = symbols[n];
			if (ELF32_ST_TYPE(symbol.st_info) != STT_FUNC || !symbol.st_size || symbol.st_name >= names.sh_size) continue;
			const char *name = &file[names.sh_offset + symbol.st_name]; // "_Z4f14cj", and maybe ".cold" or similar
			unsigned length = 0, address = 0;
			int read = 0;
			if (sscanf(name, "_Z%uf%xj%n", &length, &address, &read) != 2 || !read || (name[read] && name[read] != '.')) continue;
			s.compiled.push_back({ (uintptr_t)base + symbol.st_value, (uintptr_t)base + symbol.st_value + symbol.st_size, address });
		}
	}
	std::sort(s.compiled.begin(), s.compiled.end(), [](const Script::Compiled &a, const Script::Compiled &b) { return a.from < b.from; });
}
#endif
static void readCompiled(Script &s) {
	if (s.compiledFor == (const void *)s.amx->callback) return;
	s.ready = false;
	s.compiledFor = (const void *)s.amx->callback;
	s.compiled.clear();
	s.linksFrom = s.linksTo = 0;
	void *inside = (void *)s.amx->callback;
	std::string path = compiledFile(s.amx);
#ifndef _WIN32
	if (path.empty() && !s.name.empty()) { // the crashdetect plugin answers the native calls itself, so look for the file's name
		const std::string file = "scripts/" + s.name + ".so";
		std::pair<const std::string *, void *> search = { &file, nullptr };
		dl_iterate_phdr([](dl_phdr_info *info, size_t, void *data) {
			auto &search = *(std::pair<const std::string *, void *> *)data;
			const size_t length = strlen(info->dlpi_name), wanted = search.first->size();
			if (length < wanted || *search.first != info->dlpi_name + length - wanted) return 0;
			search.second = (void *)(info->dlpi_addr + info->dlpi_phdr[0].p_vaddr);
			return 1;
		}, &search);
		if (search.second) { inside = search.second; path = moduleAt(inside); }
	}
#endif
	if (path.empty() || !moduleRange(inside, s.moduleFrom, s.moduleTo)) return;
#ifndef _WIN32
	readSymbols(s, path, inside);
#endif
	s.ready = true;
}

// ---- Profile ----

// "profile 60" in the console: for that long, a second thread looks about 1000 times a second what the main thread is doing.
// Nothing of this is active before.
struct Profile {
	int seconds = 0; // 0: no profile
	bool started = false;
	std::atomic<bool> stop{ false }, finished{ false };
	std::thread thread;
	double total = 0, busy = 0, unknown = 0; // in seconds
	int samples = 0;
	std::map<std::pair<Script *, int>, double> callbacks, natives;
	std::map<std::pair<Script *, ucell>, double> functions;
	std::map<std::string, double> callbackNames, nativeNames, functionNames; // the same, once the script is gone or the profile ends
};
static Profile g_profile;

static int nativeIndexBefore(Script &s, ucell cip) {
	auto call = std::lower_bound(s.natives.begin(), s.natives.end(), std::make_pair(cip, -1));
	return call == s.natives.end() || call->first != cip ? -1 : call->second;
}
static void count(const Sample &sample, double time) {
	Profile &p = g_profile;
	p.total += time;
	p.samples++;
	if (sample.kind == Sample::IDLE) return;
	p.busy += time;
	for (int i = 0; i < sample.callbacks; i++) {
		bool again = false; // one that runs inside itself
		for (int j = 0; j < i; j++) again = again || (sample.callback[j].script == sample.callback[i].script && sample.callback[j].index == sample.callback[i].index);
		if (!again && sample.callback[i].script) p.callbacks[{ sample.callback[i].script, sample.callback[i].index }] += time;
	}
	if (sample.kind == Sample::UNKNOWN || !isCode(sample.script->amx, sample.address)) { p.unknown += time; return; }
	Script &s = *sample.script;
	p.functions[{ &s, functionAt(s, sample.kind == Sample::NATIVE ? sample.address - 4 : sample.address) }] += time;
	const int native = sample.kind == Sample::NATIVE ? nativeIndexBefore(s, sample.address) : -1;
	if (native >= 0) p.natives[{ &s, native }] += time;
}
// Replaces a script's addresses by names.
static void nameResults(Script &s) {
	Profile &p = g_profile;
	auto move = [&](auto &from, std::map<std::string, double> &to, auto name) {
		for (auto i = from.begin(); i != from.end();) {
			if (i->first.first != &s) { ++i; continue; }
			to[name(i->first.second)] += i->second;
			i = from.erase(i);
		}
	};
	move(p.callbacks, p.callbackNames, [&](int index) { return callback(s.amx, index) + " in " + nameOf(s); });
	move(p.natives, p.nativeNames, [&](int index) {
		const char *name = nameAt(s.amx, header(s.amx)->natives, header(s.amx)->libraries, index);
		return std::string(name ? name : "unknown");
	});
	move(p.functions, p.functionNames, [&](ucell start) {
		const AMX_HEADER &h = *header(s.amx);
		std::string name;
		for (const DebugSymbol *v : s.symbols) if (v->ident == FUNCTION && v->start <= start && v->end > start) name = v->name;
		for (int i = 0; name.empty() && h.defsize && i < (h.natives - h.publics) / h.defsize; i++) if (publicAddress(s.amx, i) == start) name = callback(s.amx, i);
		if (name.empty() && start == (ucell)h.cip) name = "main";
		if (name.empty()) return "functions without a name in " + nameOf(s) + " (compile it with -d2 or -d3 to see them)";
		std::string place = placeIn(s, start);
		place = place.substr(0, place.find_first_of("-,"));
		return name + " in " + nameOf(s) + (place.empty() ? "" : " (" + place + ")");
	});
}
static void printResults(const char *title, const std::map<std::string, double> &results, size_t most) {
	std::vector<std::pair<double, std::string>> sorted;
	for (auto &r : results) sorted.push_back({ r.second, r.first });
	std::sort(sorted.rbegin(), sorted.rend());
	if (sorted.empty()) return;
	logLine("  %s", title);
	size_t shown = 0;
	double rest = 0;
	for (auto &r : sorted) {
		if (shown < most && r.first >= g_profile.busy * 0.001) {
			logLine("  %9.1f ms %5.1f%%  %s", r.first * 1000, r.first * 100 / g_profile.busy, r.second.c_str());
			shown++;
		} else rest += r.first;
	}
	if (shown < sorted.size()) logLine("    ... and %d with less", (int)(sorted.size() - shown));
}

#ifdef _WIN32
static HANDLE g_mainThread;
static bool prepareMainThread() { // called by it
	g_execFrom = (uintptr_t)g_pawn->getAmxFunctions()[7];
	if (!g_mainThread && !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS)) return false;
	g_stackTop = __readfsdword(4);
	const unsigned char *end = (const unsigned char *)g_execFrom; // there are a few "int3" between two functions
	while ((uintptr_t)end < g_execFrom + 16384 && (end[0] != 0xCC || end[1] != 0xCC || end[2] != 0xCC)) end++;
	g_execTo = (uintptr_t)end;
	moduleRange((void *)g_execFrom, g_library[2].from, g_library[2].to); // has its own copy of the C library
	int n = 0;
	for (const char *name : { "ucrtbase.dll", "msvcrt.dll" }) { moduleRange(GetModuleHandleA(name), g_library[n].from, g_library[n].to); n++; }
	return true;
}
static bool prepareSampling(std::string &) { return true; }
// Nothing in here may wait for a lock while the main thread is stopped, it could have it.
static bool takeSample(Sample &sample, const View &view) {
	CONTEXT context;
	context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
	if (SuspendThread(g_mainThread) == (DWORD)-1) return false;
	const bool ok = GetThreadContext(g_mainThread, &context) != 0;
	if (ok) look(sample, view, { context.Eip, context.Esp, { context.Esi, context.Edi, context.Ebx, context.Ebp, context.Eax, context.Ecx, context.Edx } });
	ResumeThread(g_mainThread);
	return ok;
}
#else
static pid_t g_mainThread;
static int g_state = -1; // /proc/self/task/.../syscall
static sem_t g_taken;
static Sample g_sample;
static const View *g_view;
static std::atomic<bool> g_asked;
static bool g_handler;

static void onSample(int, siginfo_t *, void *context) {
	if (!g_asked.exchange(false)) return; // not from us
	const greg_t *registers = ((ucontext_t *)context)->uc_mcontext.gregs;
	look(g_sample, *g_view, { (uintptr_t)registers[REG_EIP], (uintptr_t)registers[REG_ESP], { (uintptr_t)registers[REG_ESI], (uintptr_t)registers[REG_EDI],
		(uintptr_t)registers[REG_EBX], (uintptr_t)registers[REG_EBP], (uintptr_t)registers[REG_EAX], (uintptr_t)registers[REG_ECX], (uintptr_t)registers[REG_EDX] } });
	sem_post(&g_taken); // one of the few things that are allowed here
}
static bool prepareMainThread() { // called by it
	g_execFrom = (uintptr_t)g_pawn->getAmxFunctions()[7];
	g_mainThread = (pid_t)syscall(SYS_gettid);
	pthread_attr_t attributes;
	void *stack;
	size_t size;
	if (pthread_getattr_np(pthread_self(), &attributes)) return false;
	pthread_attr_getstack(&attributes, &stack, &size);
	pthread_attr_destroy(&attributes);
	g_stackTop = (uintptr_t)stack + size;
	Dl_info info;
	const Elf32_Sym *symbol = nullptr;
	if (!dladdr1((void *)g_execFrom, &info, (void **)&symbol, RTLD_DL_SYMENT) || !symbol) return false;
	g_execTo = g_execFrom + symbol->st_size;
	moduleRange(dlsym(RTLD_DEFAULT, "strtol"), g_library[0].from, g_library[0].to);
	moduleRange(dlsym(RTLD_DEFAULT, "atan2f"), g_library[1].from, g_library[1].to);
	return true;
}
static bool prepareSampling(std::string &problem) {
	if (g_state < 0) g_state = open(("/proc/self/task/" + std::to_string(g_mainThread) + "/syscall").c_str(), O_RDONLY | O_CLOEXEC);
	char text;
	if (g_state < 0 || pread(g_state, &text, 1, 0) != 1) { problem = "this system doesn't say what a thread is doing (/proc/self/task/.../syscall)"; return false; }
	if (!g_handler) { // stays for good, because without one a late signal would end the server
		struct sigaction action = {}, before;
		sigaction(SIGPROF, nullptr, &before);
		if (before.sa_handler != SIG_DFL && before.sa_handler != SIG_IGN) { problem = "something else in the server is making one"; return false; }
		stack_t other;
		if (thisThread() == g_thread && !sigaltstack(nullptr, &other) && (other.ss_flags & SS_DISABLE)) { // the normal one still has what copyLeftover() reads
			static char memory[64 * 1024];
			other = {};
			other.ss_sp = memory;
			other.ss_size = sizeof memory;
			sigaltstack(&other, nullptr);
		}
		sem_init(&g_taken, 0, 0);
		action.sa_sigaction = onSample;
		action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
		if (sigaction(SIGPROF, &action, nullptr)) return false;
		g_handler = true;
	}
	return true;
}
// Whether the main thread is waiting for something. This is the quickest way to ask: "running", or the number of the system
// call it waits in. Quick matters, because until the signal arrives it can still start to wait.
static bool waiting() {
	char first = 0;
	return pread(g_state, &first, 1, 0) != 1 || first != 'r';
}
static bool takeSample(Sample &sample, const View &view) {
	const Running *running = view.running->load();
	look(sample, view, {});
	if (sample.kind == Sample::IDLE) return true; // the server's own work is never interrupted
	if (waiting()) return waiting() && view.running->load() == running; // else it went on in between
	g_view = &view;
	g_asked = true;
	if (syscall(SYS_tgkill, getpid(), g_mainThread, SIGPROF)) return false;
	timespec until;
	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_sec += 2;
	while (sem_timedwait(&g_taken, &until))
		if (errno == ETIMEDOUT) {
			if (g_asked.exchange(false)) return false; // it never arrived
			until.tv_sec += 2;
		}
	if (g_sample.kind != Sample::IDLE) { sample = g_sample; return true; }
	// The callback ended before the signal arrived. Without counting it, short ones would seem to take less time.
	sample.kind = Sample::UNKNOWN;
	sample.depth = 0;
	if (!sample.callbacks || std::find(g_scripts.begin(), g_scripts.end(), sample.callback[0].script) == g_scripts.end()) return true;
	AMX *amx = sample.callback[0].script->amx;
	if (callback(amx, sample.callback[0].index) == "unknown" || sample.callback[0].index < AMX_EXEC_MAIN) return true;
	sample.script = sample.callback[0].script;
	sample.kind = Sample::FUNCTION;
	sample.address = publicAddress(amx, sample.callback[0].index);
	return true;
}
#endif

static void profileThread() {
	Profile &p = g_profile;
	unsigned random = (unsigned)__rdtsc();
	const auto start = Clock::now();
	auto last = start;
	while (!p.stop && last - start < std::chrono::seconds(p.seconds)) {
		random = random * 1664525 + 1013904223;
		std::this_thread::sleep_for(std::chrono::microseconds(500 + (random >> 8) % 1000)); // uneven, not to be in step with timers
		std::lock_guard<std::mutex> lock(g_scriptsLock);
		for (Script *s : g_scripts) readCompiled(*s);
		Sample sample;
		const bool ok = takeSample(sample, PROFILE);
		const auto now = Clock::now();
		if (!ok) continue; // its time goes to the next one
		count(sample, std::chrono::duration<double>(now - last).count());
		last = now;
	}
	p.finished = true;
}
static void endSampling() {
	g_profile.stop = true;
	if (g_profile.thread.joinable()) g_profile.thread.join();
	g_exec = g_notProfiled;
	if (g_reports) calibrate(run, g_places);
}
static bool startProfile() {
	Profile &p = g_profile;
	std::string problem;
	if (!prepareMainThread()) return false;
	if (!prepareSampling(problem)) {
		if (!problem.empty()) logLine("Can't make a profile: %s", problem.c_str());
		return false;
	}
	p.stop = p.finished = false;
	p.total = p.busy = p.unknown = 0;
	p.samples = 0;
	p.callbackNames.clear(); p.nativeNames.clear(); p.functionNames.clear();
	g_notProfiled = g_exec;
	if (g_alone) {
		g_measuring = true;
		calibrate(profiledExec, g_live);
		g_measuring = false;
		g_exec = profiledExec;
		if (g_reports) calibrate(run, g_places); // there is one more function in between now
	} else g_exec = profiledExec;
	p.started = true;
	p.thread = std::thread(profileThread);
	return true;
}
static void stopProfile() { // the server ends
	if (!g_profile.started) return;
	endSampling();
	g_profile.started = false;
	g_profile.seconds = 0;
}
static void finishProfile() {
	Profile &p = g_profile;
	endSampling();
	for (Script *s : g_scripts) nameResults(*s);
	logLine("Profile of %.0f s: scripts ran for %.1f ms, %.1f%% of the time", p.total, p.busy * 1000, p.total > 0 ? p.busy * 100 / p.total : 0);
	printResults("Callbacks, with everything they call:", p.callbackNames, 15);
	printResults("Functions, with the natives they call but not other functions:", p.functionNames, 25);
	if (p.unknown >= p.busy * 0.001 && p.unknown > 0) logLine("  %9.1f ms %5.1f%%  function not known", p.unknown * 1000, p.unknown * 100 / p.busy);
	printResults("Natives:", p.nativeNames, 15);
	p.started = false;
	p.seconds = 0;
}

// ---- Frozen server ----

// The server does one thing at a time, so a callback that doesn't end stops everything, and none of the reports above ever comes.
// A second thread therefore looks a few times a second whether the server still goes on. Callbacks don't get slower from that.
static struct {
	double limit = 5000; // in ms, "frozen_callback_ms" in config.json. 0: off
	std::thread *thread = nullptr;
	std::mutex lock;
	std::condition_variable wake;
	bool stop = false;
	std::atomic<unsigned> ticks{ 0 }; // how often the server came round
	std::atomic<int> warnedAfter{ 0 }; // in ms, what the last warning said. 0: not frozen
	std::atomic<Clock::rep> since{ 0 };
} g_frozen;

static Lines describeFrozen(double ms) {
	Lines lines;
	std::lock_guard<std::mutex> lock(g_scriptsLock); // no script goes away while this reads it
	std::string problem;
	const bool can = prepareSampling(problem);
	for (Script *s : g_scripts) readCompiled(*s);
	Sample sample, later;
	// Compiled code only says where it is when it calls something, so try a few times.
	for (int i = 0; i < 20; i++) {
		if (!can) { look(sample, WARNING, {}); sample.depth = 0; }
		else if (!takeSample(sample, WARNING)) sample.kind = Sample::IDLE;
		if (!can || sample.depth) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	if (sample.kind == Sample::IDLE || !sample.callbacks) return lines;
	auto name = [](Script *s, int index) { return s ? callback(s->amx, index) + " in " + nameOf(*s) : "a script"; };
	const auto &first = sample.callback[sample.callbacks - 1];
	char text[64];
	snprintf(text, sizeof text, "%.*f s, now with ", ms < 9950, ms / 1000); // it can also be many callbacks in a row
	lines.push_back("This is taking too long, is the server frozen? Busy for " + (text + name(first.script, first.index)));
	if (!sample.script) return lines;
	Script &s = *sample.script;
	if (sample.callbacks > 1) lines.push_back("  Callback: " + name(sample.callback[0].script, sample.callback[0].index));
	const std::string native = can && sample.kind == Sample::NATIVE ? nativeBefore(s, sample.address) : "";
	if (!native.empty()) lines.push_back("  Last native called: " + native);
	Lines functions;
	if (sample.depth) {
		const int room = sizeof sample.frames / sizeof *sample.frames;
		Trace trace(sample.frames, sample.frames + std::min(sample.depth, room));
		functions = describe(s, trace, sample.exact);
		// It goes on while this reads the values. Leave out those of functions that ended.
		bool changed = !takeSample(later, WARNING) || later.script != &s || later.depth != sample.depth;
		for (size_t i = 0; i < trace.size(); i++) {
			if (!changed && later.frames[i].frm == trace[i].frm && functionAt(s, later.frames[i].address) == functionAt(s, trace[i].address)) continue;
			trace[i].frm = 0;
			functions.clear();
		}
		if (functions.empty()) functions = describe(s, trace, sample.exact);
		if (sample.depth > room) functions.push_back("... " + std::to_string(sample.depth - room) + " more ...");
	} else if (sample.kind == Sample::FUNCTION && can) functions = describe(s, { { sample.address, 0 } }, false);
	int number = 0;
	for (const std::string &line : functions) {
		const size_t end = line.find('\n');
		lines.push_back(line[0] == '.' ? "  " + line : "  #" + std::to_string(number++) + " " + line.substr(0, end));
		if (end != std::string::npos) lines.push_back(line.substr(end + 1));
	}
	for (int i = 1; i < sample.callbacks; i++) lines.push_back("  Called by " + name(sample.callback[i].script, sample.callback[i].index));
	return lines;
}
static void watchServer() {
	const auto pause = std::chrono::microseconds((long long)(std::min(std::max(g_frozen.limit / 20, 10.0), 250.0) * 1000));
	unsigned ticks = 0;
	Script *script = nullptr;
	int index = 0;
	double passed = 0, next = g_frozen.limit;
	auto last = Clock::now();
	std::unique_lock<std::mutex> lock(g_frozen.lock);
	while (!g_frozen.wake.wait_for(lock, pause, [] { return g_frozen.stop; })) {
		const auto now = Clock::now();
		const auto step = std::min<Clock::duration>(now - last, pause * 4); // the computer can have been asleep
		last = now;
		if (!g_running.load()) { passed = 0; next = g_frozen.limit; continue; }
		if (g_frozen.ticks != ticks) { ticks = g_frozen.ticks; passed = 0; next = g_frozen.limit; continue; }
		if (!ticks) { // still starting: every script gets its own time
			Sample sample;
			std::lock_guard<std::mutex> scripts(g_scriptsLock);
			look(sample, WARNING, {});
			if (sample.kind == Sample::IDLE || !sample.callbacks) { passed = 0; continue; }
			const auto &first = sample.callback[sample.callbacks - 1];
			if (first.script != script || first.index != index) { script = first.script; index = first.index; passed = 0; next = g_frozen.limit; continue; }
		}
		passed += std::chrono::duration<double, std::milli>(step).count();
		if (passed < next) continue;
		next = passed * 2; // not to fill the log
		const Lines lines = describeFrozen(passed);
		if (lines.empty() || g_frozen.ticks != ticks) continue; // it goes on already
		if (!g_frozen.warnedAfter) g_frozen.since = (now - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(passed))).time_since_epoch().count();
		g_frozen.warnedAfter = std::max(1, (int)passed);
		for (const std::string &line : lines) logLine("%s", line.c_str());
	}
}
static void startWatching() {
	if (g_frozen.limit <= 0 || g_frozen.thread || !prepareMainThread()) return;
#ifndef _WIN32
	sigset_t all, before; // signals for the server are not for this thread
	sigfillset(&all);
	pthread_sigmask(SIG_SETMASK, &all, &before);
#endif
	g_frozen.thread = new std::thread(watchServer);
#ifndef _WIN32
	pthread_sigmask(SIG_SETMASK, &before, nullptr);
#endif
}
static void stopWatching() {
	if (!g_frozen.thread) return;
	{ std::lock_guard<std::mutex> lock(g_frozen.lock); g_frozen.stop = true; }
	g_frozen.wake.notify_all();
	g_frozen.thread->join();
	delete g_frozen.thread;
	g_frozen.thread = nullptr;
}
static void serverGoesOn() {
	const double ms = std::chrono::duration<double, std::milli>(Clock::now() - Clock::time_point(Clock::duration(g_frozen.since.load()))).count();
	g_frozen.warnedAfter = 0;
	logLine("The server goes on, after %.1f s", ms / 1000);
}

// ---- Crashes ----

static void crashed(const std::string &reason, void *address, const std::string &caller = "") {
	const std::string module = moduleAt(address);
	Running *r = thisThread() == g_thread ? g_running.load() : nullptr;
	Script *s = r ? find(r->amx) : nullptr;
	if (!s) {
		logLine("The server crashed: %s, %s", reason.c_str(), thisThread() == g_thread ? "while no script was running" : "outside the main thread");
	} else {
		logLine("The server crashed while %s was running: %s", nameOf(*s).c_str(), reason.c_str());
		const cell cip = r->place().first, frm = r->place().second;
		const std::string native = nativeBefore(*s, cip);
		if (!native.empty()) logLine("  Last native called: %s", native.c_str());
		logLine("  Callback: %s", callback(r->amx, r->index).c_str());
		Trace trace;
		int number = 0;
		if (isCode(r->amx, cip) && follow(*r, cip - 4, frm, trace)) number = print(describe(*s, trace, true), 0);
		if (r->outer) printOuter(*r, number);
	}
	logLine("  Crashed in: %s", module.empty() ? "unknown code" : fileName(module).c_str());
	if (!caller.empty()) logLine("  Probably called by: %s", caller.c_str());
}

#ifdef _WIN32
static LPTOP_LEVEL_EXCEPTION_FILTER g_before;
static LONG WINAPI onCrash(EXCEPTION_POINTERS *e) {
	static bool again;
	if (!again) {
		again = true;
		char reason[64];
		const DWORD kind = e->ExceptionRecord->ExceptionCode;
		if (kind == EXCEPTION_ACCESS_VIOLATION) strcpy(reason, "invalid memory access");
		else if (kind == EXCEPTION_STACK_OVERFLOW) strcpy(reason, "stack overflow");
		else snprintf(reason, sizeof reason, "exception 0x%08lX", kind);
		crashed(reason, e->ExceptionRecord->ExceptionAddress);
	}
	return g_before ? g_before(e) : EXCEPTION_CONTINUE_SEARCH;
}
static void watchCrashes() { g_before = SetUnhandledExceptionFilter(onCrash); }
#else
// Many parts of the server and plugins (OpenSSL for example) don't say how their functions use the stack, so backtrace() gets
// lost there. The return addresses are still on the stack, between old values: these are the ones that follow a call.
static bool readMemory(uintptr_t from, void *to, size_t size) { // false instead of another crash
	iovec here = { to, size }, there = { (void *)from, size };
	return process_vm_readv(getpid(), &here, 1, &there, 1, 0) == (ssize_t)size;
}
static bool followsCall(uintptr_t address) {
	unsigned char b[7]; // the bytes before it
	if (!readMemory(address - 7, b, 7)) return false;
	if (b[2] == 0xE8) {
		int distance;
		memcpy(&distance, b + 3, 4);
		if (distance && !moduleAt((void *)(address + distance)).empty()) return true; // 0: code that asks for its own address
	}
	auto call = [&](int at, int mode, int size) { // call through a register or memory
		const int rm = b[at + 1] & 7;
		return b[at] == 0xFF && (b[at + 1] >> 3 & 7) == 2 && b[at + 1] >> 6 == mode && size == 2 + (mode == 1) + 4 * (mode == 2 || (mode == 0 && rm == 5)) + (mode != 3 && rm == 4);
	};
	for (int size = 2; size <= 7; size++)
		for (int mode = 0; mode < 4; mode++) if (call(7 - size, mode, size)) return true;
	return false;
}
struct NativeFrames { std::vector<void *> known, maybe; };
static NativeFrames nativeFrames(void *address, uintptr_t top) {
	NativeFrames frames;
	void *stack[48];
	const int count = backtrace(stack, 48);
	int from = 0;
	for (int i = 0; i < count; i++) if (stack[i] == address) from = i; // before that is only this handler
	bool lost = false;
	for (int i = from; i < count && !lost; i++) {
		// Lost: it gives data, or the same again and again. Code made while running has no module either, but follows a call.
		lost = i > from && moduleAt(stack[i]).empty() && (stack[i] == stack[i - 1] || !followsCall((uintptr_t)stack[i]));
		if (!lost) frames.known.push_back(stack[i]);
		else if (stack[i] == stack[i - 1]) frames.known.pop_back();
	}
	std::string symbol; // threads and the server itself start in one of these two
	const std::string last = frames.known.empty() ? "" : fileName(moduleAt(frames.known.back(), nullptr, &symbol));
	if (!lost && count < 48 && frames.known.size() > 1 && (last.rfind("libc.", 0) == 0 || symbol == "_start")) return frames;
	for (uintptr_t at = top; at < top + 16384 && frames.maybe.size() < 24; at += 4) {
		uintptr_t value;
		if (!readMemory(at, &value, 4)) break; // the end of the stack
		if (moduleAt((void *)value).empty() || !followsCall(value)) continue;
		const auto same = [&](void *a) { return a == (void *)value; };
		if (std::none_of(frames.known.begin(), frames.known.end(), same) && std::none_of(frames.maybe.begin(), frames.maybe.end(), same)) frames.maybe.push_back((void *)value);
	}
	return frames;
}
static void printFrame(void *address) {
	uintptr_t offset = 0;
	std::string symbol, module = moduleAt(address, &offset, &symbol);
	if (module.empty()) logLine("    0x%08x in unknown code", (unsigned)(uintptr_t)address);
	else logLine("    %s+0x%x %s", fileName(module).c_str(), (unsigned)offset, symbol.c_str());
}
static const int SIGNALS[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
static struct sigaction g_before[5];
static void onCrash(int number, siginfo_t *, void *context) {
	// Printing can hang if the server crashed in the middle of printing or of using memory. Then end it after a while.
	signal(SIGALRM, SIG_DFL);
	alarm(10);
	void *address = (void *)((ucontext_t *)context)->uc_mcontext.gregs[REG_EIP];
	const NativeFrames frames = nativeFrames(address, ((ucontext_t *)context)->uc_mcontext.gregs[REG_ESP]);
	std::string caller; // the first plugin or component on the way there, if it crashed in a library or the server itself
	if (!(thisThread() == g_thread && g_running.load())) {
		auto shared = [](const std::string &file) { return file.empty() || file == "omp-server" || file.rfind("lib", 0) == 0 || file.rfind("ld-", 0) == 0 || file.rfind("linux-gate", 0) == 0; };
		if (shared(fileName(moduleAt(address))))
			for (const auto *list : { &frames.known, &frames.maybe })
				for (void *frame : *list) if (caller.empty() && !shared(fileName(moduleAt(frame)))) caller = fileName(moduleAt(frame));
	}
	crashed(number == SIGABRT ? "it stopped itself (abort)" : number == SIGFPE ? "invalid calculation" : number == SIGILL ? "invalid instruction" : "invalid memory access", address, caller);
	for (size_t i = 0; i < frames.known.size() && i < 16; i++) printFrame(frames.known[i]);
	if (!frames.maybe.empty()) logLine("  Not clear from there. These calls are on the stack, some can be old:");
	for (void *frame : frames.maybe) printFrame(frame);
	alarm(0);
	for (int i = 0; i < 5; i++) sigaction(SIGNALS[i], &g_before[i], nullptr); // the crash happens again, now without us
}
static void watchCrashes() {
	static char stack[256 * 1024]; // the normal one can be full
	stack_t other = {};
	other.ss_sp = stack;
	other.ss_size = sizeof stack;
	sigaltstack(&other, nullptr);
	void *load[1];
	backtrace(load, 1); // loads what it needs, which it can't do safely later
	struct sigaction action = {};
	action.sa_sigaction = onCrash;
	action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
	for (int i = 0; i < 5; i++) sigaction(SIGNALS[i], &action, &g_before[i]);
}
#endif

struct CrashDetect final : IComponent, PawnEventHandler, ConsoleEventHandler, CoreEventHandler {
	PROVIDE_UID(0x5B1D9E64C2A7F083);
	bool active = false, ticking = false;
	IConsoleComponent *console = nullptr;
	unsigned char *exec = nullptr; // amx_Exec

	StringView componentName() const override { return "Script error and crash reports"; }
	SemanticVersion componentVersion() const override { return SemanticVersion(0, 5, 0, 0); }
	void onLoad(ICore *core) override { g_core = core; }

	bool otherCrashdetect() { // it needs to be the first in amx_Exec, and prints the same errors
		IConfig &config = g_core->getConfig();
		std::vector<StringView> plugins(config.getStringsCount("pawn.legacy_plugins"));
		config.getStrings("pawn.legacy_plugins", Span<StringView>(plugins.data(), plugins.size()));
		for (StringView plugin : plugins) if (!fileName(std::string(plugin.data(), plugin.size())).compare(0, 11, "crashdetect")) return true;
		return false;
	}
	void onInit(IComponentList *components) override {
		IConfig &config = g_core->getConfig();
		const bool *wanted = config.getBool("pawn2native.crash_reports");
		const int *whole = config.getInt("pawn2native.slow_callback_ms");
		const float *part = config.getFloat("pawn2native.slow_callback_ms");
		const double ms = whole ? *whole : part ? *part : 0;
		if (const int *limit = config.getInt("pawn2native.frozen_callback_ms")) g_frozen.limit = *limit;
		else if (const float *limit = config.getFloat("pawn2native.frozen_callback_ms")) g_frozen.limit = *limit;
		g_reports = !wanted || *wanted;
		g_pawn = components->queryComponent<IPawnComponent>();
		if (!g_pawn) return;
		const bool other = otherCrashdetect();
		if (other && g_reports) {
			logLine("The crashdetect plugin is installed too, so it does the reports. Remove it from legacy_plugins in config.json to use this one");
			g_reports = false;
		}
		g_alone = !other;
		exec = (unsigned char *)g_pawn->getAmxFunctions()[7]; // amx_Exec
		AMX amx;
		memset(&amx, 0, sizeof amx);
		amx.flags = AMX_FLAG_BROWSE;
		cell table = 0;
		((ExecFn)exec)(&amx, &table, 0); // answers with its opcode table, if it has one
		for (int i = 0; i < OPCODES; i++) g_opcodes[i] = table ? ((ucell *)table)[i] : i;
		g_thread = thisThread();
		g_server = (ExecFn)exec;
		if (ms > 0) startClock(ms);
		// Before the plugins load, so that the ones that hook it as well end up in front of this one. The crashdetect plugin
		// doesn't work like that, so with it this waits for the first script.
		// Without reports and the warning it is only needed for a profile.
		if (g_reports || ms > 0) {
			if (!other && !install()) return;
		} else late = true;
		if (g_reports) {
			calibrate(run, g_places);
			watchCrashes();
			startWatching();
			ticking = g_frozen.thread && g_core->getEventDispatcher().addEventHandler(this);
		}
		g_pawn->getEventDispatcher().addEventHandler(this, EventPriority_Highest); // before the loader, see answerQuestions()
		active = true;
		console = components->queryComponent<IConsoleComponent>();
		if (console) console->getEventDispatcher().addEventHandler(this, EventPriority_Lowest); // a script's own command goes first
	}
	bool late = false;
	bool install() {
		g_exec = (ExecFn)hook(exec, g_limit ? (void *)timedHook : g_reports ? (void *)execHook : (void *)plainHook);
		if (!g_exec) logLine("Can't work with this server version");
		return g_exec;
	}
	void onAmxLoad(IPawnScript &script) override {
		static bool tried;
		if (!g_exec && !tried && !late) { tried = true; install(); }
		Script *s = new Script;
		s->amx = script.GetAMX();
		readCode(*s, s->amx->base + header(s->amx)->cod, g_opcodes);
		identify(*s);
		if (g_alone) {
			script.Register(NATIVES, sizeof NATIVES / sizeof *NATIVES);
			answerQuestions(s->amx, (g_reports ? 1 : 0) | (g_limit ? 2 : 0), (ucell)(g_ms * 1000)); // 1: it is there. 2: it warns about slow callbacks
			for (int i = 0; const char *name = nameAt(s->amx, header(s->amx)->publics, header(s->amx)->natives, i); i++)
				if (!strcmp(name, "OnRuntimeError")) s->onError = i;
		}
		std::lock_guard<std::mutex> lock(g_scriptsLock);
		g_scripts.push_back(s);
	}
	void onAmxUnload(IPawnScript &script) override {
		if (Script *s = find(script.GetAMX())) {
			std::lock_guard<std::mutex> lock(g_scriptsLock);
			nameResults(*s);
			g_scripts.erase(std::find(g_scripts.begin(), g_scripts.end(), s));
			delete s;
		}
	}
	// A profile starts and ends between two ticks, when no script is running.
	bool onConsoleText(StringView command, StringView parameters, const ConsoleCommandSenderData &sender) override {
		if (command != StringView("profile")) return false;
		const std::string wanted(parameters.data(), parameters.size());
		const int seconds = atoi(wanted.c_str());
		std::string answer;
		if (wanted == "stop") {
			answer = g_profile.seconds ? "Stopping the profile" : "No profile is running";
			g_profile.stop = true;
		} else if (seconds < 1 || seconds > 600) answer = "Usage: profile <seconds, 1 to 600>, or profile stop";
		else if (g_profile.seconds) answer = "A profile is running already. \"profile stop\" ends it";
		else {
			g_profile.seconds = seconds;
			g_profile.stop = false;
			if (!ticking) ticking = g_core->getEventDispatcher().addEventHandler(this);
			answer = "Profiling the scripts for " + std::to_string(seconds) + " s, the result will be in the server log";
		}
		if (sender.sender == ConsoleCommandSender::Console) logLine("%s", answer.c_str());
		else console->sendMessage(sender, "[crashdetect] " + answer);
		return true;
	}
	void onConsoleCommandListRequest(FlatHashSet<StringView> &commands) override { commands.emplace("profile"); }
	void onTick(Microseconds, TimePoint) override {
		g_frozen.ticks.store(g_frozen.ticks.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
		if (UNLIKELY(g_frozen.warnedAfter.load(std::memory_order_relaxed))) serverGoesOn();
		if (UNLIKELY(g_profile.seconds)) {
			if (!g_profile.started) {
				if ((!g_exec && !install()) || !startProfile()) g_profile.seconds = 0;
			} else if (g_profile.finished) finishProfile();
		}
	}
	void onFree(IComponent *component) override {
		if (component == g_pawn) { stopWatching(); stopProfile(); g_pawn = nullptr; active = false; }
		if (component == console) console = nullptr;
	}
	void free() override {
		stopWatching();
		stopProfile();
		if (active) g_pawn->getEventDispatcher().removeEventHandler(this);
		if (console) console->getEventDispatcher().removeEventHandler(this);
		if (ticking) g_core->getEventDispatcher().removeEventHandler(this);
	}
	void reset() override {}
};
COMPONENT_ENTRY_POINT() {
	static CrashDetect *component = new CrashDetect;
	return component;
}
