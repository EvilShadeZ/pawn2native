#!/usr/bin/env python3
"""Compile any Pawn .amx to native code for a 32-bit open.mp server (Linux).

  python3 pawn2native.py --loader server/components/pawn2native-loader.so    (once: the component that loads them)
  python3 pawn2native.py server/filterscripts/x.amx     -> server/scripts/x.so
  python3 pawn2native.py server/gamemodes/gm.amx --embed   also packs the script in, so the server can load an
                                                    empty "main() {}" script instead of the real .amx

The server keeps loading the script as usual and the compiled version takes over its code. Rebuild after
recompiling a script: a compiled script ignores one it wasn't built from, which then runs as normal Pawn.
Only one script can use --embed. Functions that pause (PawnPlus tasks, sleep) or use tricks that can't be
translated stay in Pawn.

Needs g++. The loader also needs the open.mp SDK: --sdk or $SDK, and a folder with amx/amx.h: --amx-headers
or $AMXH.
"""
import argparse
import concurrent.futures as cf
import hashlib
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE / "src"
LIBS = Path("/usr/lib/i386-linux-gnu")
FLAGS = ("-m32 -O2 -fPIC -fvisibility=hidden -fno-strict-aliasing -fno-stack-protector -msse2 -mfpmath=sse "
         "-mstackrealign -DPLUGIN").split()


def run(*cmd):
    r = subprocess.run([str(c) for c in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        sys.exit(r.stdout[-3000:] or f"{cmd[0]} failed")
    return r.stdout


def main():
    near = HERE.parent / "SampSharp"  # its checkout has both, if there is one next to this folder
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("amx", type=Path, nargs="?")
    p.add_argument("--loader", type=Path, metavar="FILE", help="build the loader component")
    p.add_argument("--test-stubs", type=Path, help="also build the stub component tests/run-gamemode.sh uses")
    p.add_argument("-o", "--output", type=Path)
    p.add_argument("--embed", action="store_true", help="pack the script in, for use with an empty script")
    p.add_argument("--name", help="name in the server log (default: the script's file name)")
    p.add_argument("--work", type=Path, help="folder for intermediate files, reused to skip unchanged work")
    p.add_argument("--no-inline-floats", action="store_true", help="call float natives instead of building them in")
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 4))
    p.add_argument("--sdk", type=Path, default=os.environ.get("SDK", near / "external/sdk"))
    p.add_argument("--amx-headers", type=Path, default=os.environ.get("AMXH", near / "src/legacy/SampSharp/includes/sdk"))
    a = p.parse_args()
    if not (a.amx or a.loader or a.test_stubs):
        p.error("give a script, or --loader")
    tmp = Path(tempfile.gettempdir()) / f"pawn2native-{os.getuid()}"
    need(LIBS / "libstdc++.so.6", "32-bit libstdc++")
    for source, target in ((SRC / "loader.cpp", a.loader), (HERE / "tests/teststubs.cpp", a.test_stubs)):
        if target:
            component(source, target, tmp / "components", Path(a.sdk), Path(a.amx_headers))
    if a.amx:
        script(a, tmp)


def need(path, what):
    if not path.exists():
        sys.exit(f"missing {what}: {path}")


def link(out, work, objects, asm=""):
    """Works without g++-multilib: links the 32-bit runtime libraries by path."""
    # __dso_handle normally comes from the missing 32-bit crtbeginS.o
    (work / "extra.s").write_text('.data\n.globl __dso_handle\n.hidden __dso_handle\n__dso_handle: .long __dso_handle\n'
                                  + asm + '.section .note.GNU-stack,"",@progbits\n')
    run("g++", "-m32", "-c", work / "extra.s", "-o", work / "extra.o")
    out = out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    new = out.with_name(out.name + ".new")  # replace in one step, a running server keeps the old file
    run("g++", "-m32", "-shared", "-nostdlib", *objects, work / "extra.o",
        *(LIBS / l for l in ("libstdc++.so.6", "libm.so.6", "libc.so.6", "libgcc_s.so.1")), "-Wl,-z,defs", "-o", new)
    new.replace(out)
    print(f"built {out} ({out.stat().st_size / 1e6:.1f} MB)")


def component(source, out, work, sdk, amxh):
    """Build a component against the open.mp SDK, borrowing the 64-bit system headers."""
    need(sdk / "include/sdk.hpp", "open.mp SDK (--sdk)")
    need(amxh / "amx/amx.h", "amx.h (--amx-headers)")
    (work / "shim/gnu").mkdir(parents=True, exist_ok=True)
    (work / "shim/gnu/stubs-32.h").touch()
    version = run("g++", "-dumpversion").strip()
    includes = [work / "shim", f"/usr/include/x86_64-linux-gnu/c++/{version}", "/usr/include/x86_64-linux-gnu"]
    system = [amxh, sdk / "include", sdk / "lib/glm", sdk / "lib/robin-hood-hashing/src/include",
              sdk / "lib/span-lite/include", sdk / "lib/string-view-lite/include"]
    obj = work / (source.stem + ".o")
    run("g++", *FLAGS, "-std=c++17", "-w", "-DHAVE_STDINT_H",
        "-Dnssv_CONFIG_SELECT_STRING_VIEW=nssv_STRING_VIEW_NONSTD", "-Dspan_CONFIG_SELECT_SPAN=span_SPAN_NONSTD",
        *(f"-I{i}" for i in includes), *(x for i in system for x in ("-isystem", i)), "-c", source, "-o", obj)
    link(out, work, [obj])


def script(a, tmp):
    need(a.amx, "script")
    name = re.sub(r"[^\w.-]", "_", a.name or a.amx.stem)
    folder = a.amx.resolve().parent
    if folder.name in ("gamemodes", "filterscripts"):
        folder = folder.parent / "scripts"
    out = a.output or folder / f"{name}.so"
    work = a.work or tmp / "scripts" / name
    work.mkdir(parents=True, exist_ok=True)
    defs = [f'-DSCRIPT_NAME="{name}"'] + (["-DEMBED"] if a.embed else [])

    # Translate and compile, unless nothing changed since last time.
    parts = [SRC / f for f in ("amx2cpp.py", "runtime.h")]
    key = hashlib.sha256(b"".join(f.read_bytes() for f in [a.amx] + parts) + repr((FLAGS, a.no_inline_floats)).encode())
    keyfile = work / "key"
    if not keyfile.exists() or keyfile.read_text() != key.hexdigest():
        for f in [*work.glob("gen*"), keyfile]:
            f.unlink(missing_ok=True)
        extra = ["--no-inline-floats"] if a.no_inline_floats else []
        print(run(sys.executable, "-B", SRC / "amx2cpp.py", a.amx, work / "gen.cpp", *extra), end="")
        sources = sorted(work.glob("gen*.cpp"), key=lambda f: -f.stat().st_size)
        print(f"compiling {len(sources)} parts...", flush=True)
        with cf.ThreadPoolExecutor(a.jobs) as pool:
            list(pool.map(lambda f: run("g++", *FLAGS, "-ffreestanding", "-fno-exceptions", "-fno-rtti", f"-I{SRC}",
                                        "-c", f, "-o", f.with_suffix(".o")), sources))
        keyfile.write_text(key.hexdigest())
    objects = sorted(work.glob("gen*.o"))

    run("g++", *FLAGS, *defs, "-ffreestanding", "-fno-exceptions", "-fno-rtti", "-c", SRC / "plugin.cpp", "-o", work / "plugin.o")
    asm = ""
    if a.embed:
        print(run(sys.executable, "-B", SRC / "hollow.py", a.amx, work / "image.amx"), end="")
        asm = ('.section .rodata\n.balign 16\n.globl script_image\n.hidden script_image\nscript_image:\n'
                f'.incbin "{work / "image.amx"}"\n')
    link(out, work, [*objects, work / "plugin.o"], asm)


if __name__ == "__main__":
    main()
