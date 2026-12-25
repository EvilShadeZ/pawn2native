// A legacy plugin for sleeps.pwn with a native that pauses the script and continues it later. Needs no 32-bit libraries:
// g++ -m32 -shared -fPIC -nostdlib -ffreestanding pause-plugin.cpp -o pause-plugin.so
struct AMX { // amx.h
	void *base, *data, *callback, *debug;
	int cip, frm, hea, hlw, stk, stp, flags;
	long usertags[4]; void *userdata[4];
	int error, paramcount, pri, alt, reset_stk, reset_hea, sysreq_d;
};
typedef int (*Native)(AMX *, const int *);
struct Info { const char *name; Native fn; };
static void **exports;

static AMX *paused, state; // one pause at a time, of a callback that the server started. Real plugins copy the stack too
static int left;
static bool saved;

static int pauseFor(AMX *amx, const int *params) { // ticks, result
	if (paused) return -1;
	paused = amx; left = params[1]; saved = false;
	amx->error = 12; // AMX_ERR_SLEEP
	return params[2];
}
static const Info natives[] = {{"PauseFor", pauseFor}, {nullptr, nullptr}};

#define EXPORT extern "C" __attribute__((visibility("default")))
EXPORT unsigned Supports() { return 0x0200 | 0x10000 | 0x20000; } // version, natives, ProcessTick
EXPORT bool Load(void **data) { exports = (void **)data[0x10]; return true; }
EXPORT void Unload() {}
EXPORT int AmxLoad(AMX *amx) { return ((int (*)(AMX *, const Info *, int))exports[33])(amx, natives, -1); } // amx_Register
EXPORT int AmxUnload(AMX *) { return 0; }
EXPORT void ProcessTick() {
	if (!paused) return;
	if (!saved) state = *paused, saved = true; // amx_Exec left everything there
	if (left-- > 0) return;
	AMX *amx = paused;
	paused = nullptr;
	amx->cip = state.cip; amx->frm = state.frm; amx->hea = state.hea; amx->stk = state.stk; amx->pri = state.pri; amx->alt = state.alt;
	amx->reset_stk = state.reset_stk; amx->reset_hea = state.reset_hea;
	int result;
	((int (*)(AMX *, int *, int))exports[7])(amx, &result, -2); // amx_Exec with AMX_EXEC_CONT
}
