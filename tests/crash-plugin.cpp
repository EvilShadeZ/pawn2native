// A legacy plugin for crash.pwn with one native, which crashes. Needs no 32-bit libraries:
// g++ -m32 -shared -fPIC -nostdlib -ffreestanding crash-plugin.cpp -o crash-plugin.so
struct AMX;
typedef int (*Native)(AMX *, const int *);
struct Info { const char *name; Native fn; };
static void **exports;

static int crash(AMX *, const int *) { *(volatile int *)4 = 1; return 1; }
static const Info natives[] = {{"CrashNow", crash}, {nullptr, nullptr}};

#define EXPORT extern "C" __attribute__((visibility("default")))
EXPORT unsigned Supports() { return 0x0200 | 0x10000; } // version, natives
EXPORT bool Load(void **data) { exports = (void **)data[0x10]; return true; }
EXPORT void Unload() {}
EXPORT int AmxLoad(AMX *amx) { return ((int (*)(AMX *, const Info *, int))exports[33])(amx, natives, -1); } // amx_Register
EXPORT int AmxUnload(AMX *) { return 0; }
