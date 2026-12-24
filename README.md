# pawn2native

Compiles Pawn `.amx` scripts to native code for [open.mp](https://open.mp) servers on Linux and Windows.

It translates the compiled bytecode, so it needs no changes to the script and works with any Pawn compiler
output, including `-O2`. Experimental.

## Use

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
- To stop using a compiled script, move its file out of the folder and restart.

## Needs

- Python 3.8+.
- For Linux servers: g++ and the 32-bit C++ runtime (`libstdc++6:i386`, on Arch `lib32-gcc-libs`). g++-multilib isn't needed.
- For Windows servers: 32-bit MinGW g++. On Ubuntu and Debian that is the package `g++-mingw-w64-i686`.
- Only to build the Linux loader yourself: the open.mp SDK (`--sdk` or `$SDK`) and a folder with `amx/amx.h` (`--amx-headers` or `$AMXH`).
  A SampSharp checkout next to this folder is found by itself.

## Speed

How long one round of each test in [`tests/bench.pwn`](tests/bench.pwn) takes as a normal `.amx` and compiled:

| Test | What one round does | `.amx` | Compiled | Compiled is |
|---|---|---|---|---|
| Sieve | finds the primes below 5,000 in a global array | 177 µs | 11.6 µs | 15× faster |
| Text | makes a 60 letter sentence upper case and removes its spaces, letter by letter | 2.4 µs | 0.20 µs | 12× faster |
| Sort | insertion sort of 500 numbers | 1.8 ms | 0.16 ms | 11× faster |
| Loops | 10,000 loop rounds of integer maths | 106 µs | 12.1 µs | 9× faster |
| Distances | compares 100 player positions with 200 places: 20,000 3D distance checks with floats, no natives for positions | 3.3 ms | 0.43 ms | 7× faster |
| Calls | 8,361 calls of a tiny script function (recursive `fib(18)`) | 94 µs | 26.6 µs | 3.5× faster |
| Natives | 2,000 calls of `IsPlayerConnected` and `GetPlayerState` | 37 µs | 21 µs | 1.7× faster |
| Formatting | 100 calls of `format` with a string, a number and a float | 17.9 µs | 16.2 µs | 1.1× faster |
| Callbacks | 1,000 calls of an empty callback through `CallLocalFunction` | 58 µs | 63 µs | about the same |

The same tests with the crashdetect plugin loaded:

| Test | `.amx` | Compiled | Compiled is |
|---|---|---|---|
| Sieve | 366 µs | 11.4 µs | 32× faster |
| Text | 4.5 µs | 0.20 µs | 22× faster |
| Sort | 3.3 ms | 0.16 ms | 21× faster |
| Loops | 277 µs | 12.0 µs | 23× faster |
| Distances | 8.0 ms | 0.43 ms | 18× faster |
| Calls | 171 µs | 26.6 µs | 6× faster |
| Natives | 101 µs | 20 µs | 5× faster |
| Formatting | 22.1 µs | 16.1 µs | 1.4× faster |
| Callbacks | 147 µs | 117 µs | 1.3× faster |

crashdetect doesn't make anything faster. It slows normal Pawn down, up to about three times, and hardly affects compiled
loops, so the difference between the two is larger.

These are small loops on a Ryzen 7 5800X (Linux, `-O1`), not a real gamemode: work done in Pawn gets much faster, while
time spent inside natives, plugins or the database stays the same.

## Limits

- Functions that pause (PawnPlus tasks, `sleep`) stay in Pawn, and so do the functions that call them.
- Functions that jump to computed addresses or use their caller's stack frame stay in Pawn. Compiled code can call them.
- Libraries that rewrite the script's own code at startup only work where the build recognises them. `___` from
  [pp_va](https://github.com/itsneufox/pp_va) works: functions that use it stay in Pawn. The build lists everything left in Pawn.
- Natives are called the same way Pawn calls them, so plugins and components work as before, at the same cost.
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
| `src/loader.cpp` | the component that loads the scripts folder |
| `src/plugin.cpp`, `src/script_api.h` | the part inside each compiled script that connects it |
| `tests/compare.sh`, `tests/compare-server.sh` | small scripts, compiled against interpreted |
| `tests/compare.py` | the same on Linux and Windows, run by GitHub for every change |
| `tests/bench.pwn` | the speed tests above |
| `tests/run-gamemode.sh` | runs a real gamemode with no network and a fake database |

The tests need a server folder: `SERVER=path/to/server tests/compare.sh`.

## Licence

MIT, see [LICENSE](LICENSE).
