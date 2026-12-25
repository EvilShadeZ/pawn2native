# pawn2native

Compiles Pawn `.amx` scripts to native code for [open.mp](https://open.mp) servers on Linux and Windows.

It translates the compiled bytecode, so it needs no changes to the script and works with any Pawn compiler
output, including `-O2`. Experimental.

## Use

Download `pawn2native.exe` (Windows) or `pawn2native` (Linux) from the [releases](https://github.com/EvilShadeZ/pawn2native/releases).
It is one file with everything inside, nothing else to install. Pick the one for the system your server runs on.

1. Once, put the loader component in the server's `components` folder:
   ```
   pawn2native --loader path/to/server/components/pawn2native-loader.dll
   ```
   (`pawn2native-loader.so` on Linux, where you first allow the download to run: `chmod +x pawn2native`)
2. After every Pawn compile, compile the script. This writes `path/to/server/scripts/gamemode.dll` (or `.so`):
   ```
   pawn2native path/to/server/gamemodes/gamemode.amx
   ```
   On Windows you can also drop the `.amx` on `pawn2native.exe`.

The first run unpacks about 80 MB, to `%LOCALAPPDATA%\pawn2native` or `~/.cache/pawn2native`. You can delete that folder at any time.
The programs packed in have their own licences: see `licences` in the unpacked folder, also for their source code.
Windows or an antivirus program may warn about it, because the file isn't signed and unpacks itself.

Everything below works the same with the single file: write `pawn2native` instead of `python3 pawn2native.py`. The one
difference is that it only compiles for the system it runs on.

### With Python and your own g++

Put the loader component in the server's `components` folder once. Download it from the
[releases](https://github.com/EvilShadeZ/pawn2native/releases): `pawn2native-loader.dll` for Windows, or
`pawn2native-loader.so` for Linux (needs glibc 2.34 or newer: Ubuntu 22.04, Debian 12). To build the Linux one yourself:
```bash
python3 pawn2native.py --loader path/to/server/components/pawn2native-loader.so
```
Compile a script after every Pawn compile. This writes `path/to/server/scripts/gamemode.so`:
```bash
python3 pawn2native.py path/to/server/gamemodes/gamemode.amx
```
For a Windows server, add `--target windows` to get a `.dll` (the default when you run it on Windows).

The loader loads every `.so` (or `.dll` on Windows) in the server's `scripts` folder. The server still loads the `.amx` as usual, and
the compiled version takes over its code.

With `--embed`, the script is packed into the `.so` as well. The server can then load an empty script
(`empty.pwn`) instead of the real `.amx`. Only one script can use `--embed`.

- To try changes quickly, just compile the Pawn script and restart. A changed `.amx` runs as normal Pawn until you run
  `pawn2native.py` again, and the log says so.
- With `--embed` and an empty script, the loader looks for the `.amx` with the same name in `gamemodes` and `filterscripts`.
  If it is newer than the compiled script and different, it runs that one instead.
- `--fast-maths` also builds simple maths natives into the script instead of calling them: `floatsqroot`, `floatabs`,
  `floatround`, `floatsin`, `floatcos`, `floattan`, `asin`, `acos`, `atan`, `atan2`, `min`, `max` and `clamp`. The results are the same
  as in Pawn. If a plugin or library hooks one of these, build without it: the hook would be skipped.
- To stop using a compiled script, move its file out of the folder and restart.

## Needs

The single file needs nothing (Windows 10 or newer, or any 64-bit Linux). Without it:

- Python 3.8+.
- For Linux servers: g++ and the 32-bit C++ runtime (`libstdc++6:i386`, on Arch `lib32-gcc-libs`). g++-multilib isn't needed.
- For Windows servers: 32-bit MinGW g++. On Ubuntu and Debian that is the package `g++-mingw-w64-i686`.
- Only to build the Linux loader yourself: the open.mp SDK (`--sdk` or `$SDK`) and a folder with `amx/amx.h` (`--amx-headers` or `$AMXH`).
  A SampSharp checkout next to this folder is found by itself.

## Speed

Time for one round of each test in [`tests/bench.pwn`](tests/bench.pwn). **Lower is faster.**

| Test | Pawn | Pawn + crashdetect | Compiled | Compiled + crashdetect |
|---|---|---|---|---|
| Loops | 106 µs | 277 µs | **12 µs** | **12 µs** |
| Sieve | 177 µs | 366 µs | **12 µs** | **11 µs** |
| Sort | 1800 µs | 3300 µs | **160 µs** | **160 µs** |
| Distances | 3300 µs | 8000 µs | **430 µs** | **430 µs** |
| Text | 2.4 µs | 4.5 µs | **0.2 µs** | **0.2 µs** |
| Calls | 94 µs | 171 µs | **27 µs** | **27 µs** |
| Natives | 37 µs | 101 µs | **21 µs** | **20 µs** |
| Formatting | 18 µs | 22 µs | **16 µs** | **16 µs** |
| SmallCallbacks | 230 µs | 555 µs | **100 µs** | **150 µs** |
| Callbacks | 60 µs | 150 µs | **65 µs** | **119 µs** |

The crashdetect plugin slows Pawn down. Compiled code runs at the same speed with it, except for callbacks.

What one round does:

- **Loops:** 10,000 loop rounds of integer maths.
- **Sieve:** finds the prime numbers below 5,000 in a global array.
- **Sort:** insertion sort of 500 numbers.
- **Distances:** compares 100 player positions with 200 places, 20,000 distance checks in 3D. The positions are already in
  arrays, so no natives are used to get them.
- **Text:** makes a 60 letter sentence upper case and removes its spaces, letter by letter.
- **Calls:** 8,361 calls of a tiny script function (recursive `fib(18)`).
- **Natives:** 2,000 calls of `IsPlayerConnected` and `GetPlayerState`.
- **Formatting:** 100 calls of `format` with a string, a number and a float.
- **SmallCallbacks:** 1,000 calls through `CallLocalFunction` of a callback with a loop over 10 array cells.
- **Callbacks:** the same with an empty callback, so there is nothing to speed up. This is only the cost of the server
  starting a callback, which still goes through the AMX machine.

These are small loops on a Ryzen 7 5800X (Linux, `-O1`), not a real gamemode: work done in Pawn gets much faster, while
time spent inside natives, plugins or the database stays the same.

### With `--fast-maths`

Time for one call of each native in [`tests/bench-maths.pwn`](tests/bench-maths.pwn). **Lower is faster.**

| Native | Pawn | Compiled | Compiled with `--fast-maths` |
|---|---|---|---|
| `floatround` | 107 ns | 94 ns | **3.0 ns** |
| `floatround`, `floatround_floor` | 107 ns | 93 ns | **3.0 ns** |
| `floatround`, `floatround_ceil` | 107 ns | 94 ns | **2.9 ns** |
| `floatround`, `floatround_tozero` | 105 ns | 94 ns | **2.8 ns** |
| `asin` | 56 ns | 48 ns | **24 ns** |
| `acos` | 55 ns | 46 ns | **19 ns** |
| `atan` | 49 ns | 41 ns | **15 ns** |
| `atan2` | 74 ns | 60 ns | **32 ns** |
| `floatsin` | 63 ns | 31 ns | **27 ns** |
| `floatcos` | 60 ns | 31 ns | **27 ns** |
| `floattan` | 69 ns | 41 ns | **38 ns** |
| `floatsqroot` | 18 ns | 5.3 ns | **4.3 ns** |
| `floatabs` | 19 ns | 5.1 ns | **3.9 ns** |
| `min` | 16 ns | 4.0 ns | **2.6 ns** |
| `max` | 16 ns | 4.0 ns | **2.6 ns** |
| `clamp` | 16 ns | 5.1 ns | **3.0 ns** |
| *the loop without a native, floats* | 12 ns | 3.9 ns | 3.9 ns |
| *the loop without a native, integers* | 10 ns | 1.4 ns | 1.4 ns |

Every time includes the loop around the call, which reads a number from an array and adds up the results. The last two rows show
how much of it that is. Each number is the middle one of five server starts on the same PC as above. Windows was not measured.

## Limits

- Functions that pause (PawnPlus tasks, `sleep`) run compiled until the first pause and continue in Pawn after it.
  A few can't, such as one that starts with a loop. Those stay in Pawn, and so do the functions that call them.
- Functions that jump to computed addresses or use their caller's stack frame stay in Pawn. Compiled code can call them.
- Some libraries change the script's own code while it starts. During startup and the first 200 ticks, functions that were
  changed, and the compiled functions that call them, go back to Pawn. The log says so. Later changes are not noticed.
  With `--embed` this only works for libraries the build recognises, such as the ones below.
- `___` from [pp_va](https://github.com/itsneufox/pp_va) works: functions that use it stay in Pawn. The build lists everything
  left in Pawn.
- neufox's other PawnPlus libraries work too: [pp_hooks](https://github.com/itsneufox/pp_hooks) and
  [pp_foreach](https://github.com/itsneufox/pp_foreach). Functions that call a function hooked with `hook function` stay in Pawn.
- YSI rewrites the script while it starts, so such a script starts as normal Pawn. Compiled code takes over right after
  that, except for the functions YSI changed. Tested with one large YSI 5 gamemode and the scripts in `tests/ysi_tests`, not with
  every YSI library.
  `--embed` does not work with it.
- Compiled code calls natives directly, without the AMX machine, for components and legacy plugins alike. The native itself
  is the same function Pawn uses, so it works as before and takes as long as before.
- crashdetect reports script errors in compiled code with the same functions, lines and values as in Pawn (compile the
  script with `-d3` for line numbers). With `--embed` it only shows addresses and callback names. Its slow-callback
  warnings and native names don't work in compiled code.
- Only the 32-bit open.mp server. The Windows version is new and has only run small test scripts.

## Files

| File | Purpose |
|---|---|
| `pawn2native.py` | the command |
| `src/amx2cpp.py`, `src/runtime.h` | bytecode to C++ |
| `src/hollow.py` | copy of a script with its compiled code wiped (used by `--embed`) |
| `release/` | makes the single-file versions, `build.py` there says how |
| `src/loader.cpp` | the component that loads the scripts folder |
| `src/plugin.cpp`, `src/script_api.h` | the part inside each compiled script that connects it |
| `tests/compare.sh`, `tests/compare-server.sh` | small scripts, compiled against interpreted |
| `tests/compare.py` | the same on Linux and Windows, run by GitHub for every change |
| `tests/api_version.py` | fails when the part shared by loader and scripts changes without a new version number |
| `tests/ysi_tests/` | YSI 5 scripts that check every answer, `run.py` there runs them as Pawn and compiled |
| `tests/run-legacy.sh` | legacy plugins: pp_foreach, pp_hooks, streamer, and a crash with crashdetect. Linux only |
| `tests/bench.pwn`, `tests/bench-maths.pwn` | the speed tests above |
| `tests/run-gamemode.sh` | runs a real gamemode with no network and a fake database |

The tests need a server folder: `SERVER=path/to/server tests/compare.sh`.

## Licence

MIT, see [LICENSE](LICENSE).
