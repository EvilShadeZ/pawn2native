#!/usr/bin/env python3
"""Compile any Pawn .amx to native code for a 32-bit open.mp server (Linux or Windows).

  python3 pawn2native.py server/filterscripts/x.amx     -> server/scripts/x.so
  python3 pawn2native.py server/gamemodes/gm.amx --embed   also packs the script in, so the server can load an
                                                    empty "main() {}" script instead of the real .amx

The server keeps loading the script as usual and the compiled version takes over its code. Rebuild after
recompiling a script: until then the new .amx runs as normal Pawn, also when an empty script is loaded.
Only one script can use --embed. Functions that pause (PawnPlus tasks, sleep) or use tricks that can't be
translated stay in Pawn.

--target windows makes a .dll instead of a .so. On Linux that needs MinGW (package g++-mingw-w64-i686).

Needs g++. The server also needs the loader: https://github.com/EvilShadeZ/pawn2native/releases, or build_loader.py makes it.
"""
import argparse
import concurrent.futures as cf
import hashlib
import os
import re
import shutil
import subprocess
import sys
import struct
import tempfile
import zlib
from pathlib import Path

VERSION = "0.6.1"  # of the compiler (tag v0.6.1). The loader has its own number, in src/loader.cpp
PACKED = os.environ.get("PAWN2NATIVE_PACKED")  # the single-file version, made by release/build.py: how it was started
HERE = (Path(__file__).absolute() if PACKED else Path(__file__).resolve()).parent  # windows.c may give a short name, keep it
SRC = HERE / "src"
LIBS = next((p for p in (HERE.parent / "lib32", *map(Path, ("/usr/lib/i386-linux-gnu", "/usr/lib32"))) if (p / "libstdc++.so.6").exists()),
            Path("/usr/lib/i386-linux-gnu"))  # single-file version, Debian/Ubuntu, Arch
# Without this, g++ looks up the long names of folders again, and its linker can't use every letter in those.
PACKED_FLAGS = ["-no-canonical-prefixes"] if PACKED and os.name == "nt" else []
FLAGS = PACKED_FLAGS + "-m32 -O2 -fno-strict-aliasing -fno-stack-protector -msse2 -mfpmath=sse -mstackrealign -DPLUGIN".split()
LINUX_FLAGS = FLAGS + ["-fPIC", "-fvisibility=hidden"]
FREESTANDING = "-ffreestanding -fno-exceptions -fno-rtti".split()
DOC = __doc__.replace("python3 pawn2native.py", PACKED).split("\nNeeds g++.")[0] if PACKED else __doc__


def run(*cmd):
    r = subprocess.run([str(c) for c in cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")  # g++ writes file names in UTF-8
    if r.returncode:
        sys.exit(r.stdout[-3000:] or f"{cmd[0]} failed")
    return r.stdout


def main():
    sys.stdout.reconfigure(errors="replace")  # Windows can't print every file name
    p = argparse.ArgumentParser(description=DOC, formatter_class=argparse.RawDescriptionHelpFormatter)
    if PACKED:
        p.prog = Path(PACKED).name
    p.add_argument("amx", type=Path, nargs="?")
    p.add_argument("--version", action="version", version=f"pawn2native {VERSION}")
    p.add_argument("--loader", nargs="?", const=True, help=argparse.SUPPRESS)  # until 0.6.0
    p.add_argument("--target", choices=("linux", "windows"), default="windows" if os.name == "nt" else "linux")
    p.add_argument("-o", "--output", type=Path)
    p.add_argument("--embed", action="store_true", help="pack the script in, for use with an empty script")
    p.add_argument("--name", help="name in the server log (default: the script's file name)")
    p.add_argument("--work", type=Path, help="folder for intermediate files, reused to skip unchanged work")
    p.add_argument("--slow-maths", action="store_true",
                   help="call all maths natives instead of building them in, for scripts with a hook on one of them")
    p.add_argument("--slow-strings", action="store_true", help="the same for strcmp, strfind and strlen")
    p.add_argument("--no-inline-floats", action="store_true", help=argparse.SUPPRESS)  # these two are from before --slow-maths
    p.add_argument("--fast-maths", action="store_true", help=argparse.SUPPRESS)
    p.add_argument("--pauses", metavar="NATIVES", help="natives of plugins that pause the script (A,B). The code after them then runs compiled too. "
                   "Those of PawnPlus are known already, and others are named in the server log")
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 4))
    a = p.parse_args()
    if a.slow_maths and a.fast_maths:
        p.error("--slow-maths and --fast-maths are opposites")
    if a.loader:
        sys.exit("The loader is a separate download now: https://github.com/EvilShadeZ/pawn2native/releases\n"
                 "Put it in the server's components folder.")
    if not a.amx:
        p.error("give a script")
    tmp = Path(tempfile.gettempdir()) / f"pawn2native-{getattr(os, 'getuid', int)()}"
    if a.target == "linux":
        need(LIBS / "libstdc++.so.6", "32-bit libstdc++")
    script(a, tmp)


def need(path, what):
    if not path.exists():
        sys.exit(f"missing {what}: {path}")


def windows_compiler():
    """32-bit MinGW: the cross compiler on Linux, or a g++ made for 32-bit Windows."""
    if PACKED and os.name == "nt":
        return str(HERE.parent / "mingw32/bin/g++.exe")
    for gxx in ("i686-w64-mingw32-g++", "g++"):
        if shutil.which(gxx) and re.match(r"i[36]86-.*mingw", run(gxx, "-dumpmachine")):
            return gxx
    sys.exit("missing 32-bit MinGW g++ (on Ubuntu and Debian: sudo apt install g++-mingw-w64-i686)")


def replace(new, out):
    new.replace(out)
    print(f"built {out} ({out.stat().st_size / 1e6:.1f} MB)")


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
    replace(new, out)


def link_dll(gxx, out, work, objects, image, maths):
    """Uses only DLLs that every Windows has. For maths that is ucrtbase, like the server: msvcrt's results can differ."""
    if image:
        (work / "extra.s").write_text('.section .rdata,"dr"\n.balign 16\n.globl _script_image\n_script_image:\n'
                                      f'.incbin "{image.absolute().as_posix()}"\n', encoding="utf-8")
        run(gxx, "-c", work / "extra.s", "-o", work / "extra.o")
        objects = [*objects, work / "extra.o"]
    out = out.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    new = out.with_name(out.name + ".new")
    run(gxx, *PACKED_FLAGS, "-m32", "-shared", "-nostdlib", "-s", *objects, "-lgcc", *["-lucrtbase"] * maths, "-lmsvcrt", "-lkernel32", "-o", work / "linked.dll")
    shutil.copyfile(work / "linked.dll", new)  # the linker can't write to every folder name
    replace(new, out)


def script(a, tmp):
    need(a.amx, "script")
    windows = a.target == "windows"
    gxx, flags = (windows_compiler(), FLAGS) if windows else ("g++", LINUX_FLAGS)
    name = re.sub(r"[^\w.-]", "_", a.name or a.amx.stem)
    folder = a.amx.resolve().parent
    if folder.name in ("gamemodes", "filterscripts"):
        folder = folder.parent / "scripts"
    out = a.output or folder / f"{name}{'.dll' if windows else '.so'}"
    maths = [o for o, on in (("--slow-maths", a.slow_maths), ("--no-inline-floats", a.no_inline_floats), ("--fast-maths", a.fast_maths)) if on]
    options = maths + ["--slow-strings"] * a.slow_strings + (["--pauses=" + ",".join(sorted(set(a.pauses.replace(" ", "").split(","))))] if a.pauses else [])
    # Builds that differ in more than the script's contents can run at the same time, so they don't share a folder.
    unique = zlib.crc32(repr((str(a.amx.resolve()), a.embed, options)).encode())
    work = a.work or tmp / f"scripts-{a.target}" / f"{re.sub(r'[^!-~]', '_', name)}-{unique:08x}"
    work.mkdir(parents=True, exist_ok=True)
    # The loader compares this with the .amx the server loads. Debug information after the script doesn't count.
    raw = a.amx.read_bytes()
    crc = zlib.crc32(raw[:struct.unpack_from("<I", raw)[0]])
    defs = [f'-DSCRIPT_NAME="{name}"', f"-DSOURCE_CRC={crc}u"] + (["-DEMBED"] if a.embed else [])

    # Translate and compile, unless nothing changed since last time.
    parts = [SRC / f for f in ("amx2cpp.py", "runtime.h")]
    key = hashlib.sha256(b"".join(f.read_bytes() for f in [a.amx] + parts) + repr((gxx, flags, options, PACKED and str(HERE))).encode())
    keyfile = work / "key"
    if not keyfile.exists() or keyfile.read_text() != key.hexdigest():
        for f in [*work.glob("gen*"), keyfile]:
            f.unlink(missing_ok=True)
        extra = options + ["--windows"] * windows
        print(run(sys.executable, "-B", SRC / "amx2cpp.py", a.amx, work / "gen.cpp", "--plugin", *extra), end="")
        sources = sorted(work.glob("gen*.cpp"), key=lambda f: -f.stat().st_size)
        print(f"compiling {len(sources)} parts...", flush=True)
        with cf.ThreadPoolExecutor(a.jobs) as pool:
            list(pool.map(lambda f: run(gxx, *flags, *FREESTANDING, f"-I{SRC}", *["-Og"] * (f.name == "gen.long.cpp"),
                                        "-c", f, "-o", f.with_suffix(".o")), sources))
        keyfile.write_text(key.hexdigest())
    objects = sorted(work.glob("gen*.o"))

    run(gxx, *flags, *defs, *FREESTANDING, "-c", SRC / "plugin.cpp", "-o", work / "plugin.o")
    objects.append(work / "plugin.o")
    image = work / "image.amx" if a.embed else None
    if image:
        print(run(sys.executable, "-B", SRC / "hollow.py", a.amx, image, *options), end="")
    if windows:
        return link_dll(gxx, out, work, objects, image, not maths or "--fast-maths" in maths)
    asm = ('.section .rodata\n.balign 16\n.globl script_image\n.hidden script_image\nscript_image:\n'
           f'.incbin "{image.resolve()}"\n') if image else ""
    link(out, work, objects, asm)


if __name__ == "__main__":
    main()
