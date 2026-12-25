// The start of the single-file pawn2native for Linux. build.py puts the packed files after it.
// Run as the download: unpacks them once into ~/.cache/pawn2native and starts pawn2native.py with the packed Python.
// It is also in the unpacked folder under the names python3, g++, cc1plus, as and so on, next to the real NAME.real.
// There it starts the real one with the packed libraries, so nothing depends on what the computer has installed.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

struct Trailer { char id[24]; uint64_t payload; char magic[8]; }; // the last bytes of the download
struct Entry { uint32_t kind, path, size; };                       // then the path, then the contents
enum { FILE_ = 0, PROGRAM, WRAPPER, END };

static char self[PATH_MAX];

static int drop_file(const char *path, const struct stat *s, int type, struct FTW *f) {
	return remove(path);
}

static const char *unfinished; // half unpacked folder

static void die(const char *format, ...) {
	va_list args;
	va_start(args, format);
	fputs("pawn2native: ", stderr);
	vfprintf(stderr, format, args);
	fputc('\n', stderr);
	if (unfinished) nftw(unfinished, drop_file, 16, FTW_DEPTH | FTW_PHYS);
	exit(1);
}

static char *join(const char *a, const char *b) {
	char *s;
	if (asprintf(&s, "%s%s", a, b) < 0) die("out of memory");
	return s;
}

static void make_folders(char *path) { // everything before the last slash
	for (char *p = path + 1; (p = strchr(p, '/')); p++) {
		*p = 0;
		if (mkdir(path, 0700) && errno != EEXIST) die("can't make %s: %s", path, strerror(errno));
		*p = '/';
	}
}

static void need(gzFile in, void *to, unsigned size) {
	if (size && gzread(in, to, size) != (int)size) die("this file is damaged, download it again");
}

static void unpack(int fd, const struct Trailer *t, const char *folder) {
	static char buffer[1 << 18];
	char *stub = NULL;
	lseek(fd, t->payload, SEEK_SET);
	gzFile in = gzdopen(dup(fd), "rb");
	for (;;) {
		struct Entry e;
		char name[1024];
		need(in, &e, sizeof e);
		if (e.kind == END) break;
		if (e.path >= sizeof name) die("this file is damaged, download it again");
		need(in, name, e.path);
		name[e.path] = 0;
		char *path = join(folder, name);
		make_folders(path);
		if (e.kind == WRAPPER && stub) {
			if (link(stub, path)) die("can't write %s: %s", path, strerror(errno));
			continue;
		}
		int out = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, e.kind == FILE_ ? 0600 : 0700);
		if (out < 0) die("can't write %s: %s", path, strerror(errno));
		uint64_t left = e.kind == WRAPPER ? t->payload : e.size, at = 0;
		while (left) {
			unsigned n = left < sizeof buffer ? left : sizeof buffer;
			if (e.kind != WRAPPER) need(in, buffer, n);
			else if (pread(fd, buffer, n, at) != n) die("can't read %s", self);
			if (write(out, buffer, n) != n) die("can't write %s: %s", path, strerror(errno ? errno : ENOSPC));
			left -= n;
			at += n;
		}
		if (close(out)) die("can't write %s: %s", path, strerror(errno));
		if (e.kind == WRAPPER) stub = path;
	}
	gzclose(in);
}

static char *unpacked(int fd, const struct Trailer *t) {
	const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
	char *base = cache && *cache == '/' ? join(cache, "/pawn2native/") : home && *home == '/' ? join(home, "/.cache/pawn2native/") : NULL;
	if (!base) die("needs a home folder (HOME) to unpack into");
	char *folder = join(join(base, t->id), "/"), *done = join(folder, "done");
	struct stat s;
	if (stat(done, &s)) {
		fprintf(stderr, "First run: unpacking to %s\n", folder);
		// In a folder of its own first, so that another run never sees half of it.
		char *temporary;
		if (asprintf(&temporary, "%s%s.%d/", base, t->id, (int)getpid()) < 0) die("out of memory");
		unfinished = temporary;
		unpack(fd, t, temporary);
		close(open(join(temporary, "done"), O_WRONLY | O_CREAT, 0600));
		temporary[strlen(temporary) - 1] = 0;
		folder[strlen(folder) - 1] = 0;
		if (rename(temporary, folder)) {
			if (stat(done, &s)) die("can't write %s: %s", folder, strerror(errno));
			nftw(temporary, drop_file, 16, FTW_DEPTH | FTW_PHYS); // another run was first
		}
		unfinished = NULL;
		strcat(folder, "/"); // still has room
	}
	return folder;
}

int main(int argc, char **argv) {
	ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
	if (n < 0) die("can't read /proc/self/exe");
	char **args = calloc(argc + 8, sizeof *args);
	int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC), k = 0;
	struct Trailer t;
	off_t size = lseek(fd, 0, SEEK_END);
	if (pread(fd, &t, sizeof t, size - sizeof t) == sizeof t && !memcmp(t.magic, "P2NPACK1", 8)) {
		// Settings meant for the installed Python and g++ must not reach the packed ones.
		static const char *const drop[] = {"PYTHONHOME", "PYTHONPATH", "PYTHONSTARTUP", "GCC_EXEC_PREFIX", "COMPILER_PATH", "LIBRARY_PATH",
			"CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LD_PRELOAD", "LD_LIBRARY_PATH", "LD_RUN_PATH"};
		for (unsigned i = 0; i < sizeof drop / sizeof *drop; i++) unsetenv(drop[i]);
		char *folder = unpacked(fd, &t), *bin = join(folder, "usr/bin"), *path = getenv("PATH");
		setenv("PATH", path && *path ? join(join(bin, ":"), path) : bin, 1);
		setenv("PYTHONNOUSERSITE", "1", 1);
		setenv("LC_ALL", "C.UTF-8", 1); // needs no files of the computer
		setenv("PAWN2NATIVE_PACKED", argv[0], 1);
		args[k++] = join(bin, "/python3");
		args[k++] = "-B";
		args[k++] = join(folder, "app/pawn2native.py");
		for (int i = 1; i < argc; i++) args[k++] = argv[i];
		execv(args[0], args);
		die("can't start %s: %s", args[0], strerror(errno));
	}
	char *real = join(self, ".real"), *root = join(self, "");
	for (char *slash; (slash = strrchr(root, '/')); *slash = 0) {
		slash[1] = 0;
		char *ld = join(root, "lib64/ld.so");
		if (!access(ld, X_OK)) {
			args[k++] = ld;
			args[k++] = "--library-path";
			args[k++] = join(root, "lib64");
			args[k++] = "--argv0";
			args[k++] = argv[0];
			args[k++] = real;
			for (int i = 1; i < argc; i++) args[k++] = argv[i];
			execv(ld, args);
			die("can't start %s: %s", ld, strerror(errno));
		}
	}
	die("this file is damaged, download it again. If that does not help, delete ~/.cache/pawn2native");
}
