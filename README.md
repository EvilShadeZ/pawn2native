# pawn2native

Compiles Pawn `.amx` scripts to native code for 32-bit [open.mp](https://open.mp) servers on Linux and Windows, so they run faster.
It needs no changes to the script. Experimental.

**Everything about using it is in the [wiki](https://github.com/EvilShadeZ/pawn2native/wiki).**

## Quick start

1. Download `pawn2native.exe` (Windows) or `pawn2native` (Linux) from the [releases](https://github.com/EvilShadeZ/pawn2native/releases).
2. Once, download the newest loader from the [releases](https://github.com/EvilShadeZ/pawn2native/releases) too, `pawn2native-loader.dll` (Windows) or
   `pawn2native-loader.so` (Linux), and [put it in the server's `components` folder](https://github.com/EvilShadeZ/pawn2native/wiki/Launching).
3. After every Pawn compile, [compile the script](https://github.com/EvilShadeZ/pawn2native/wiki/Compiling):
   ```
   pawn2native path/to/server/gamemodes/gamemode.amx
   ```
   (on Linux, first run `chmod +x pawn2native` once, and then write `./pawn2native`)
4. Start the server and look for `compiled code active` in the [log](https://github.com/EvilShadeZ/pawn2native/wiki/Log-messages).

More: [build options](https://github.com/EvilShadeZ/pawn2native/wiki/Build-options), [plugins and libraries](https://github.com/EvilShadeZ/pawn2native/wiki/Plugins-and-libraries),
[what stays in Pawn](https://github.com/EvilShadeZ/pawn2native/wiki/What-stays-in-Pawn), [updating](https://github.com/EvilShadeZ/pawn2native/wiki/Updating), [how it works](https://github.com/EvilShadeZ/pawn2native/wiki/How-it-works).

## Benchmarks

Work done in Pawn, such as loops, arrays and maths, gets much faster. Time spent inside natives, plugins or the database stays the same.

**[See the benchmarks](https://github.com/EvilShadeZ/pawn2native/wiki/Benchmarks)**, with how they were measured and the scripts used.

## Working on pawn2native

To run it from the source code, use `python3 pawn2native.py` with [your own g++](https://github.com/EvilShadeZ/pawn2native/wiki/Compiling#with-python-and-your-own-g).

To build the Linux loader yourself, you also need the open.mp SDK (`--sdk` or `$SDK`) and a folder with `amx/amx.h` (`--amx-headers` or
`$AMXH`). A SampSharp checkout next to this folder is found by itself.
```bash
python3 build_loader.py path/to/server/components/pawn2native-loader.so
```
`--crashdetect FILE` does the same for the optional [pawn2native-crashdetect](https://github.com/EvilShadeZ/pawn2native/wiki/pawn2native-crashdetect).

## Versions

Every release has the compiler and the newest loader in it. The loader rarely changes, and the server log says when a new one is needed. A new
loader also runs scripts that were compiled with 0.2.0 or later.

The loader has a number of its own, `LOADER_VERSION` in `src/direct.h`, that goes up when it changes. The compiler writes it into every script as
the loader it expects, together with the oldest loader that can run it. A loader in between tries the script and says so in the log.

## Files

| File | Purpose |
|---|---|
| `pawn2native.py` | the command: compiles scripts |
| `build_loader.py` | builds the loader and crashdetect for Linux |
| `src/amx2cpp.py`, `src/runtime.h` | bytecode to C++ |
| `src/hollow.py` | copy of a script with its compiled code wiped (used by `--embed`) |
| `release/` | makes the single-file versions, `build.py` there says how |
| `src/loader.cpp` | the component that loads the scripts folder |
| `src/crashdetect.cpp` | the optional component for error and crash reports, slow callbacks and profiles |
| `src/hook.h`, `src/direct.h` | start compiled callbacks without the interpreter. `"pawn2native": {"direct_callbacks": false}` in `config.json` turns it off |
| `src/plugin.cpp`, `src/script_api.h` | the part inside each compiled script that connects it |
| `tests/compare.sh`, `tests/compare-server.sh` | small scripts, compiled against interpreted |
| `tests/compare.py` | the same on Linux and Windows, run by GitHub for every change |
| `tests/reports.py`, `tests/mistakes.pwn`, `tests/dropin.pwn`, `tests/frozen.pwn` | what that component reports, for Pawn and compiled scripts |
| `tests/api_version.py` | fails when the part shared by loader and scripts changes without a new version number |
| `tests/old_releases.py` | scripts compiled with older releases, on the new loader |
| `tests/ysi_tests/` | YSI 5 scripts that check every answer, `run.py` there runs them as Pawn and compiled |
| `tests/run-legacy.sh` | legacy plugins: PawnPlus threads and forks, a pausing native, pp_foreach, pp_hooks, streamer, and a crash with crashdetect. Linux only |
| `tests/bench.pwn`, `tests/bench-maths.pwn`, `tests/bench-pause.pwn`, `tests/bench-heavy.pwn` | the speed tests on the wiki |
| `tests/run-gamemode.sh` | runs a real gamemode with no network and a fake database |

The tests need a server folder: `SERVER=path/to/server tests/compare.sh`.

## Licence

MIT, see [LICENSE](LICENSE).

The programs packed in the single-file download have their own licences: see `licences` in the folder it unpacks to, also for their
source code.
