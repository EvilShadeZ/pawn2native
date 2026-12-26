#!/usr/bin/env python3
"""Build the server components for Linux: the loader for compiled scripts, and crashdetect.

  python3 build_loader.py server/components/pawn2native-loader.so
  python3 build_loader.py --crashdetect server/components/pawn2native-crashdetect.so    (optional: reports script errors and crashes)

Needs g++, the open.mp SDK (--sdk or $SDK) and a folder with amx/amx.h (--amx-headers or $AMXH). A SampSharp checkout next to this
folder has both and is found by itself. The Windows ones are built with Visual Studio, see .github/workflows/build.yml.
Ready-made ones for both: https://github.com/EvilShadeZ/pawn2native/releases
"""
import argparse
import os
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from pawn2native import HERE, LIBS, LINUX_FLAGS, SRC, link, need, run  # noqa: E402


def component(source, out, work, sdk, amxh):
    """Build a component against the open.mp SDK, borrowing the 64-bit system headers."""
    need(sdk / "include/sdk.hpp", "open.mp SDK (--sdk)")
    need(amxh / "amx/amx.h", "amx.h (--amx-headers)")
    (work / "shim/gnu").mkdir(parents=True, exist_ok=True)
    (work / "shim/gnu/stubs-32.h").touch()
    version = run("g++", "-dumpversion").strip()
    includes = [work / "shim", f"/usr/include/x86_64-linux-gnu/c++/{version}", "/usr/include/x86_64-linux-gnu"]
    system = [amxh, amxh / "linux", sdk / "include", sdk / "lib/glm", sdk / "lib/robin-hood-hashing/src/include",
              sdk / "lib/span-lite/include", sdk / "lib/string-view-lite/include"]
    obj = work / (source.stem + ".o")
    run("g++", *LINUX_FLAGS, "-std=c++17", "-w", "-DHAVE_STDINT_H",
        "-Dnssv_CONFIG_SELECT_STRING_VIEW=nssv_STRING_VIEW_NONSTD", "-Dspan_CONFIG_SELECT_SPAN=span_SPAN_NONSTD",
        *(f"-I{i}" for i in includes), *(x for i in system for x in ("-isystem", i)), "-c", source, "-o", obj)
    link(out, work, [obj])


if __name__ == "__main__":
    if os.name == "nt":
        sys.exit(__doc__)
    near = HERE.parent / "SampSharp"
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("loader", type=Path, nargs="?")
    p.add_argument("--crashdetect", type=Path, metavar="FILE")
    p.add_argument("--test-stubs", type=Path, metavar="FILE", help="the stub component that tests/run-gamemode.sh uses")
    p.add_argument("--sdk", type=Path, default=os.environ.get("SDK", near / "external/sdk"))
    p.add_argument("--amx-headers", type=Path, default=os.environ.get("AMXH", near / "src/legacy/SampSharp/includes/sdk"))
    a = p.parse_args()
    if not (a.loader or a.crashdetect or a.test_stubs):
        p.error("give a file to build")
    need(LIBS / "libstdc++.so.6", "32-bit libstdc++")
    work = Path(tempfile.gettempdir()) / f"pawn2native-{os.getuid()}" / "components"
    for source, target in ((SRC / "loader.cpp", a.loader), (SRC / "crashdetect.cpp", a.crashdetect), (HERE / "tests/teststubs.cpp", a.test_stubs)):
        if target:
            component(source, target, work, Path(a.sdk), Path(a.amx_headers))
