// The start of the single-file pawn2native for Windows. build.py puts the packed files after it.
// Unpacks them once into %LOCALAPPDATA%\pawn2native and starts pawn2native.py with the packed Python.
// Python comes first in the file, as it is, and unpacks the rest itself (unpack.py).
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

struct Trailer { char id[24]; uint64_t payload; char magic[8]; }; // the last bytes of the download
struct Entry { uint32_t kind, path, size; };                       // then the path, then the contents
enum { END = 3 };
enum { LONG_PATH = 2048 };

static void finish(int code) { // after a double click or a script dropped on the file, the window would close at once
	DWORD ids[2];
	if (GetConsoleProcessList(ids, 2) == 1) {
		fputws(L"\nPress Enter to close this window.", stdout);
		fflush(stdout);
		getwchar();
	}
	ExitProcess(code);
}

static wchar_t unfinished[2100]; // command that removes a half unpacked folder

static void die(const wchar_t *format, ...) {
	va_list args;
	va_start(args, format);
	fputws(L"pawn2native: ", stderr);
	vfwprintf(stderr, format, args);
	fputwc(L'\n', stderr);
	if (*unfinished) _wsystem(unfinished);
	finish(1);
}

static wchar_t *text(const wchar_t *format, ...) {
	wchar_t *s = malloc(LONG_PATH * sizeof *s);
	va_list args;
	va_start(args, format);
	if (!s || _vsnwprintf(s, LONG_PATH - 1, format, args) < 0) die(L"a folder name is too long");
	s[LONG_PATH - 1] = 0;
	return s;
}

static wchar_t *variable(const wchar_t *name) {
	wchar_t *s = malloc(LONG_PATH * sizeof *s);
	DWORD n = s ? GetEnvironmentVariableW(name, s, LONG_PATH) : 0;
	return n && n < LONG_PATH ? s : NULL;
}

static wchar_t *simple(wchar_t *path) { // the assembler and linker can't use every letter in folder names, the short name has none
	for (const wchar_t *c = path; *c; c++)
		if (*c > 126) {
			wchar_t *s = malloc(LONG_PATH * sizeof *s);
			DWORD n = s ? GetShortPathNameW(path, s, LONG_PATH) : 0;
			return n && n < LONG_PATH ? s : path;
		}
	return path;
}

static int exists(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

static void make_folders(wchar_t *path) { // everything before the last backslash
	for (wchar_t *p = path + 3; (p = wcschr(p, L'\\')); p++) {
		*p = 0;
		CreateDirectoryW(path, NULL);
		*p = L'\\';
	}
}

static int run(wchar_t *command) {
	STARTUPINFOW start = {sizeof start};
	PROCESS_INFORMATION process;
	DWORD code = 1;
	if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &start, &process))
		die(L"can't start %ls (error %lu). An antivirus program may have blocked it.", command, GetLastError());
	WaitForSingleObject(process.hProcess, INFINITE);
	GetExitCodeProcess(process.hProcess, &code);
	CloseHandle(process.hProcess);
	CloseHandle(process.hThread);
	return code;
}

static void unpack(FILE *in, const struct Trailer *t, const wchar_t *folder) {
	static char buffer[1 << 18];
	_fseeki64(in, t->payload, SEEK_SET);
	for (;;) {
		struct Entry e;
		char name[1024] = "";
		if (fread(&e, sizeof e, 1, in) != 1) die(L"this file is damaged, download it again");
		if (e.kind == END) break;
		if (e.path >= sizeof name || fread(name, 1, e.path, in) != e.path) die(L"this file is damaged, download it again");
		wchar_t *path = text(L"%ls\\%hs", folder, name);
		for (wchar_t *p = path; *p; p++)
			if (*p == L'/') *p = L'\\';
		make_folders(path);
		FILE *out = _wfopen(path, L"wb");
		if (!out) die(L"can't write %ls", path);
		for (uint32_t left = e.size; left;) {
			uint32_t n = left < sizeof buffer ? left : sizeof buffer;
			if (fread(buffer, 1, n, in) != n) die(L"this file is damaged, download it again");
			if (fwrite(buffer, 1, n, out) != n) die(L"can't write %ls, is the disk full?", path);
			left -= n;
		}
		if (fclose(out)) die(L"can't write %ls, is the disk full?", path);
	}
	wchar_t *python = text(L"\"%ls\\python\\python.exe\" -B \"%ls\\python\\unpack.py\"", folder, folder);
	if (run(python)) die(L"unpacking did not work");
}

static BOOL WINAPI ignore(DWORD event) { return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT; } // Python handles it

int wmain(void) {
	static wchar_t self[LONG_PATH];
	struct Trailer t;
	if (!GetModuleFileNameW(NULL, self, LONG_PATH)) die(L"can't find itself");
	FILE *in = _wfopen(self, L"rb");
	if (!in || _fseeki64(in, -(int)sizeof t, SEEK_END) || fread(&t, sizeof t, 1, in) != 1 || memcmp(t.magic, "P2NPACK1", 8))
		die(L"this file is damaged, download it again");
	// Settings meant for another g++ must not reach the packed one.
	static const wchar_t *const drop[] = {L"GCC_EXEC_PREFIX", L"COMPILER_PATH", L"LIBRARY_PATH", L"CPATH", L"C_INCLUDE_PATH", L"CPLUS_INCLUDE_PATH"};
	for (unsigned i = 0; i < sizeof drop / sizeof *drop; i++) SetEnvironmentVariableW(drop[i], NULL);
	wchar_t *base = variable(L"LOCALAPPDATA");
	if (!base) base = variable(L"TEMP");
	if (!base) die(L"needs LOCALAPPDATA to know where to unpack");
	base = text(L"%ls\\pawn2native", simple(base));
	wchar_t *folder = text(L"%ls\\%hs", base, t.id), *done = text(L"%ls\\done", folder);
	SetConsoleCtrlHandler(ignore, TRUE);
	if (!exists(done)) {
		fwprintf(stderr, L"First run: unpacking to %ls\n", folder);
		// In a folder of its own first, so that another run never sees half of it.
		wchar_t *temporary = text(L"%ls.%lu", folder, GetCurrentProcessId());
		swprintf(unfinished, 2100, L"rd /s /q \"%ls\"", temporary);
		unpack(in, &t, temporary);
		// Antivirus programs look at new files for a moment, and a folder can't be renamed during that.
		for (int i = 0; !MoveFileExW(temporary, folder, 0); i++) {
			if (exists(done)) { // another run was first
				_wsystem(unfinished);
				break;
			}
			if (i == 150) die(L"can't rename %ls (error %lu)", temporary, GetLastError());
			Sleep(100);
		}
		*unfinished = 0;
	}
	fclose(in);
	SetEnvironmentVariableW(L"PAWN2NATIVE_PACKED", self);
	static wchar_t path[32768], longer[32768 + LONG_PATH];
	GetEnvironmentVariableW(L"PATH", path, 32768);
	swprintf(longer, sizeof longer / sizeof *longer, L"%ls\\mingw32\\bin;%ls", folder, path);
	SetEnvironmentVariableW(L"PATH", longer);
	wchar_t *temp = variable(L"TEMP");
	if (temp) {
		SetEnvironmentVariableW(L"TEMP", simple(temp));
		SetEnvironmentVariableW(L"TMP", simple(temp));
	}
	// The arguments exactly as they were typed: everything after the program's own name.
	const wchar_t *rest = GetCommandLineW();
	for (int quoted = 0; *rest && (quoted || (*rest != L' ' && *rest != L'\t')); rest++) quoted ^= *rest == L'"';
	wchar_t *command = malloc((wcslen(rest) + 3 * LONG_PATH) * sizeof *command);
	if (!command) die(L"out of memory");
	swprintf(command, wcslen(rest) + 3 * LONG_PATH, L"\"%ls\\python\\python.exe\" -B \"%ls\\app\\pawn2native.py\"%ls", folder, folder, rest);
	finish(run(command));
	return 0;
}
