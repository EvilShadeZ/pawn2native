# pawn2native

Compiles Pawn `.amx` scripts to native code for [open.mp](https://open.mp) servers (32-bit Linux).

It translates the compiled bytecode, so it needs no changes to the script and works with any Pawn compiler
output, including `-O2`. Experimental.

## Use

Put the loader component in the server's `components` folder once. Download `pawn2native-loader.so` from the
[releases](https://github.com/EvilShadeZ/pawn2native/releases) (needs glibc 2.34 or newer: Ubuntu 22.04, Debian 12),
or build it:
```bash
python3 pawn2native.py --loader path/to/server/components/pawn2native-loader.so
```
Compile a script after every Pawn compile. This writes `path/to/server/scripts/gamemode.so`:
```bash
python3 pawn2native.py path/to/server/gamemodes/gamemode.amx
```
The loader loads every `.so` in the server's `scripts` folder. The server still loads the `.amx` as usual, and
the compiled version takes over its code.

With `--embed`, the script is packed into the `.so` as well. The server can then load an empty script
(`empty.pwn`) instead of the real `.amx`. Only one script can use `--embed`.

- A compiled script ignores an `.amx` it wasn't built from, which then runs as normal Pawn. The log says so.
  With `--embed` and an empty script there is nothing to compare, so remember to rebuild.
- To stop using a compiled script, move its `.so` out of the folder and restart.

## Needs

- Python 3.8+, g++, and the 32-bit C++ runtime (`libstdc++6:i386`). g++-multilib isn't needed.
- Only to build the loader yourself: the open.mp SDK (`--sdk` or `$SDK`) and a folder with `amx/amx.h` (`--amx-headers` or `$AMXH`).
  A SampSharp checkout next to this folder is found by itself.

## Limits

- Functions that pause (PawnPlus tasks, `sleep`), jump to computed addresses or use their caller's stack frame
  stay in Pawn, and so do the functions that call them. The build lists them.
- Natives are called the same way Pawn calls them, so plugins and components work as before, at the same cost.
- crashdetect can't see inside compiled code: no line numbers and no slow-callback warnings there.
- Linux only.

## Files

| File | Purpose |
|---|---|
| `pawn2native.py` | the command |
| `src/amx2cpp.py`, `src/runtime.h` | bytecode to C++ |
| `src/hollow.py` | copy of a script with its compiled code wiped (used by `--embed`) |
| `src/loader.cpp` | the component that loads the scripts folder |
| `src/plugin.cpp`, `src/script_api.h` | the part inside each compiled script that connects it |
| `tests/compare.sh`, `tests/compare-server.sh` | small scripts, compiled against interpreted |
| `tests/run-gamemode.sh` | runs a real gamemode with no network and a fake database |

The tests need a server folder: `SERVER=path/to/server tests/compare.sh`.

## Licence

MIT, see [LICENSE](LICENSE).
