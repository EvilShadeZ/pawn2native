#!/usr/bin/env python3
"""Checks the reports of the crashdetect component: the same for Pawn and compiled scripts, and with the right contents.

  python3 reports.py build server-folder work-folder [linux|windows]    compile the scripts
  python3 reports.py server-folder work-folder loader-component crashdetect-component
"""
import difflib
import re
import shutil
import subprocess
import sys
from pathlib import Path

import compare
from compare import EXT, HERE, PAWN2NATIVE, WINDOWS, serve

# What has to be in the report of errors.pwn, with -d3 and with -d0.
EXPECTED = ("Error in errors-d3: array index out of bounds|  Index 50, but the array has 10 elements (0 to 9)|  Callback: Bounds|"
            "  #0 ReadGlobal (i=50) at errors.pwn:8|  #1 Middle (i=50) at errors.pwn:13|  #2 Bounds (i=50) at errors.pwn:36",
            "Error in errors-d3: division by zero|  Callback: Division|  #0 Divide (a=7, b=0) at errors.pwn:17",
            "  #2 CallsPawn (i=60) at errors.pwn:33|  #3 Mixed (i=60) at errors.pwn:46",
            "  Called by CallLocalFunction, from Nested in errors-d3|  #3 Nested (i=70) at errors.pwn:51")
EXPECTED_D0 = ("Error in errors-d0: division by zero|  Callback: Division", "Error in errors-d0: invalid memory access|  Callback: Address")
CRASH = ("The server crashed while crash-d3 was running: invalid memory access|  Last native called: CrashNow|  Callback: OnGameModeInit|"
         "  #0 Deep (n=2, f=1.500000, text=\"direct\") at crash.pwn:15", "  Crashed in: crash-plugin.so")


def build(server, work, target):
    qawno = server / "qawno"
    for name in ("errors-d3", "errors-d0", "crash-d3", "slow-d0", "profile-d3"):
        source, level = name.split("-")
        env = dict(compare.os.environ, LD_LIBRARY_PATH=str(qawno))
        subprocess.run([str(c) for c in (qawno / ("pawncc.exe" if WINDOWS else "pawncc"), HERE / f"{source}.pwn", f"-i{qawno / 'include'}",
                                         f"-o{work / name}", "-;+", "-(+", f"-{level}")], env=env, check=True)
        ext = ".dll" if target == "windows" else ".so"
        subprocess.run([*PAWN2NATIVE, str(work / f"{name}.amx"), "--target", target, "-o", str(work / "plain" / (name + ext))], check=True)


def report(text):
    return [l.removeprefix("[crashdetect] ") for l in text.splitlines() if l.startswith("[crashdetect] ")]


def check(label, lines, expected, same=None):
    text = "|".join(lines)
    missing = [e for e in expected if e not in text]
    # Compiled code knows the exact line in one more case.
    differ = [l for l in difflib.ndiff(same or lines, lines) if l[0] in "+-" and "#0 Deep" not in l]
    print(f"{label}: {'FAILED' if missing or differ else 'ok'}", flush=True)
    if missing or differ:
        print("\n".join(["missing:", *missing, "different from Pawn:", *differ, "report:", *lines]))
    return bool(missing or differ)


def slow(label, text, also=()):
    lines = report(text)
    names = [re.match(r"Slow callback: (\w+) in slow-d0 took (\d+\.\d) ms$", l) for l in lines if l.startswith("Slow callback")]
    first = {m[1]: float(m[2]) for m in names[::-1] if m}
    ok = all(names) and [m[1] for m in names] == ["SlowAlone", "SlowOuter", "SlowSum", "SlowOften", "SlowOften"] and \
        all(20 <= ms < 100 for ms in first.values()) and sum("of that in SlowInner in slow-d0" in l for l in lines) == 1 and \
        sum("of that in" in l for l in lines) == 1 and any("more times since the last warning" in l for l in lines) and "SLOW done" in text
    print(f"slow callbacks, {label}: {'ok' if ok else 'FAILED'}", flush=True)
    if not ok:
        print("\n".join(lines))
    return not ok


def profile(label, text):
    """Whether the profile agrees with the times that the script measured itself."""
    lines = report(text)
    # The callbacks come first, so for a name that is in two lists that one counts.
    found = {m[2]: float(m[1]) for m in (re.match(r" +(\d+\.\d) ms +\d+\.\d%  (\w+)", l) for l in lines[::-1]) if m}
    real = re.search(r"PROFILE Mix (\d+) MixMore (\d+) Cells (\d+) Texts (\d+)", text)
    ok = bool(real) and any(l.startswith("Profile of 5 s: scripts ran for") for l in lines) and {"Work", "Outer", "Inner", "format"} <= found.keys()
    if ok:
        total = sum(map(int, real.groups()))
        # MixMore also runs in Outer, so it can have more. The reading of the clock counts for Work or its natives.
        for name, ms in zip(("Mix", "MixMore", "Cells", "Texts"), map(int, real.groups())):
            ok = ok and found.get(name, 0) > ms * 0.7 and (name == "MixMore" or found[name] < ms * 1.3)
        ok = ok and abs(found["Work"] - total) < total * 0.2 and found["format"] > found["Texts"] * 0.8 and found["Inner"] <= found["Outer"]
    print(f"profile, {label}: {'ok' if ok else 'FAILED'}", flush=True)
    if not ok:
        print("\n".join([*lines, real[0] if real else "no times"]))
    return not ok


def main():
    server, work = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    loader, component = Path(sys.argv[3]).resolve(), Path(sys.argv[4]).resolve()
    bad = 0
    for name, expected in (("errors-d3", EXPECTED), ("errors-d0", EXPECTED_D0)):
        pawn = report(serve(server, work, name, "ERRORS done 1", components=[component]))
        bad += check(f"{name}, Pawn", pawn, expected)
        bad += check(f"{name}, compiled", report(serve(server, work, name, "ERRORS done 1", loader, work / "plain" / (name + EXT), components=[component])), expected, pawn)
    for label, script in (("Pawn", None), ("compiled", work / "plain" / ("slow-d0" + EXT))):
        bad += slow(label, serve(server, work, "slow-d0", "SLOW done", loader if script else None, script, components=[component], settings={"slow_callback_ms": 20}))
        script = script and work / "plain" / ("profile-d3" + EXT)
        if not WINDOWS or not script:  # compiled functions have no names on Windows
            bad += profile(label, serve(server, work, "profile-d3", "PROFILE done", loader if script else None, script, components=[component]))
    if not WINDOWS:
        plugin = work / "crash-plugin.so"
        subprocess.run(["g++", "-m32", "-shared", "-fPIC", "-nostdlib", "-ffreestanding", str(HERE / "crash-plugin.cpp"), "-o", str(plugin)], check=True)
        copy = work / "crash-server"
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(server, copy, ignore=shutil.ignore_patterns("qawno", "plugins"))
        (copy / "scriptfiles").mkdir(exist_ok=True)
        (copy / "scriptfiles/case.txt").write_text("1")
        for label, script in (("Pawn", None), ("compiled", work / "plain" / ("crash-d3" + EXT))):
            text = serve(copy, work, "crash-d3", "Crashed in", loader if script else None, script, components=[component], plugins=[plugin])
            bad += check(f"crash-d3, {label}", report(text), CRASH)
    return bad


if __name__ == "__main__":
    if len(sys.argv) < 5 and "build" not in sys.argv:
        sys.exit(__doc__)
    if sys.argv[1] == "build":
        build(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), sys.argv[4] if len(sys.argv) > 4 else "windows" if WINDOWS else "linux")
    else:
        sys.exit(main())
