// A legacy plugin for crash.pwn with one native, which crashes. Needs no 32-bit libraries:
// g++ -m32 -shared -fPIC -nostdlib -ffreestanding crash-plugin.cpp -o crash-plugin.so
struct AMX;
typedef int (*Native)(AMX *, const int *);
struct Info { const char *name; Native fn; };
static void **exports;

// With CRASH_THREAD in the environment it crashes in libc on another thread, like a plugin with its own threads.
extern "C" { char *getenv(const char *); unsigned strlen(const char *); int pthread_create(unsigned long *, const void *, void *(*)(void *), void *); unsigned sleep(unsigned); }
#define SHOWN extern "C" __attribute__((visibility("default"), noinline))
static volatile int length;
SHOWN void InnerCall(const char *text) { length = strlen(text); length = length + 1; }
SHOWN void OuterCall(const char *text) { // ebp is an ordinary register here, as in most code without frame pointers
	const void *loop[2] = { loop, getenv("CRASH_THREAD")[0] == '1' ? nullptr : loop }; // looks like a frame that was called by itself, from address 0 or from data
	asm volatile("push %%ebp; mov %2, %%ebp; push %0; call *%1; pop %0; pop %%ebp" : : "S"(text), "D"(InnerCall), "b"(loop) : "eax", "ecx", "edx", "memory", "cc");
	length = length + 1;
}
static void *thread(void *) { OuterCall((const char *)4); return nullptr; }
static int crash(AMX *, const int *) {
	unsigned long id;
	if (getenv("CRASH_THREAD")) { pthread_create(&id, nullptr, thread, nullptr); sleep(5); }
	*(volatile int *)4 = 1; return 1;
}
static const Info natives[] = {{"CrashNow", crash}, {nullptr, nullptr}};

#define EXPORT extern "C" __attribute__((visibility("default")))
EXPORT unsigned Supports() { return 0x0200 | 0x10000; } // version, natives
EXPORT bool Load(void **data) { exports = (void **)data[0x10]; return true; }
EXPORT void Unload() {}
EXPORT int AmxLoad(AMX *amx) { return ((int (*)(AMX *, const Info *, int))exports[33])(amx, natives, -1); } // amx_Register
EXPORT int AmxUnload(AMX *) { return 0; }
