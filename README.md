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

## Limits

- Functions that pause (PawnPlus tasks, `sleep`) stay in Pawn, and so do the functions that call them.
- Functions that jump to computed addresses or use their caller's stack frame stay in Pawn. Compiled code can call them.
- Libraries that rewrite the script's own code at startup only work where the build recognises them. `___` from
  [pp_va](https://github.com/itsneufox/pp_va) works: functions that use it stay in Pawn. The build lists everything left in Pawn.
- Natives are called the same way Pawn calls them, so plugins and components work as before, at the same cost.
- crashdetect can't see inside compiled code: no line numbers and no slow-callback warnings there.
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
| `tests/run-gamemode.sh` | runs a real gamemode with no network and a fake database |

The tests need a server folder: `SERVER=path/to/server tests/compare.sh`.

## Licence

MIT, see [LICENSE](LICENSE).
