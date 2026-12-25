#!/usr/bin/env python3
"""Checks the reports of the crashdetect component: the same for Pawn and compiled scripts, and with the right contents.

  python3 reports.py build server-folder work-folder [linux|windows]    compile the scripts
  python3 reports.py server-folder work-folder loader-component crashdetect-component
"""
import os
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
CRASH_THREAD = ("The server crashed: invalid memory access, outside the main thread|  Crashed in: libc.so.6|  Probably called by: crash-plugin.so|", " InnerCall", " OuterCall", "empty: 0")


def build(server, work, target):
    qawno = server / "qawno"
    for name in ("errors-d3", "errors-d0", "crash-d3", "slow-d1", "profile-d3", "mistakes-d3", "mistakes-d1", "dropin-d3", "dropin-d0", "frozen-d3", "frozen-d0"):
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


def index(value, size):
    return f"array index out of bounds|  Index {value}, but the array has {size} elements (0 to {size - 1})"


# Every report of mistakes.pwn in order: the callback, the error, and the functions of -d3 without their lines.
MISTAKES = [
    ("OnGameModeInit", index(-1, 10), ["OnGameModeInit ()"]),
    ("ReadBelow", index(-1, 10), ["ReadAt (i=-1)", "ReadBelow ()"]),
    ("ReadAbove", index(10, 10), ["ReadAt (i=10)", "ReadAbove ()"]),
    ("ReadFarBelow", index(-2147483648, 10), ["ReadAt (i=-2147483648)", "ReadFarBelow ()"]),
    ("ReadFarAbove", index(2147483647, 10), ["ReadAt (i=2147483647)", "ReadFarAbove ()"]),
    ("WriteBelow", index(-1, 10), ["WriteAt (i=-1, value=5)", "WriteBelow ()"]),
    ("WriteAbove", index(10, 10), ["WriteAt (i=10, value=5)", "WriteAbove ()"]),
    ("LocalBelow", index(-1, 5), ["Local (i=-1)", "LocalBelow ()"]),
    ("LocalAbove", index(5, 5), ["Local (i=5)", "LocalAbove ()"]),
    ("RowBelow", index(-1, 3), ["Grid (row=-1, column=0)", "RowBelow ()"]),
    ("RowAbove", index(3, 3), ["Grid (row=3, column=0)", "RowAbove ()"]),
    ("ColumnBelow", index(-1, 4), ["Grid (row=1, column=-1)", "ColumnBelow ()"]),
    ("ColumnAbove", index(4, 4), ["Grid (row=1, column=4)", "ColumnAbove ()"]),
    ("TextAbove", index(16, 16), ["Letter (i=16)", "TextAbove ()"]),
    ("OneAbove", index(1, 1), ["One (i=1)", "OneAbove ()"]),
    ("NoPlayer", index(65535, 1000), ["Score (playerid=65535)", "NoPlayer ()"]),
    ("LoopTooFar", index(10, 10), ["LoopTooFar ()"]),
    ("DivideByZero", "division by zero", ["Divide (a=7, b=0)", "DivideByZero ()"]),
    ("RemainderOfZero", "division by zero", ["Remainder (a=7, b=0)", "RemainderOfZero ()"]),
    ("EndlessRecursion", "out of stack memory", ["Forever (n="]),
    ("FiveDeep", index(10, 10), ['Fifth (i=10, name="Bob")', "Fourth (i=9)", "Third (i=8, part=1.500000)", "Second (i=7)", "First (i=6)", "FiveDeep ()"]),
    ("InsideCall", index(11, 10), ["ReadAt (i=11)", "InsideCall ()", "OuterCall ()"]),
    ("InsideRemote", index(12, 10), ["ReadAt (i=12)", "InsideRemote ()", "OuterRemote ()"]),
    ("TwoCallsDeep", index(13, 10), ["ReadAt (i=13)", "TwoCallsDeep ()", "MiddleCall ()", "TopCall ()"]),
]


def mistakes(label, script, text):
    """Each mistake is reported once, in order, with the right error, index, callback, functions, values and line."""
    source = (HERE / "mistakes.pwn").read_text().splitlines()
    line = {name: n for n, l in enumerate(source, 1) if "// fails:" in l for name in l.split("// fails:")[1].split()}
    found = "|".join(report(text)).split("|Error in ")
    found[0] = found[0].removeprefix("Error in ")
    bad = [] if len(found) == len(MISTAKES) else [f"{len(found)} reports, expected {len(MISTAKES)}"]
    for one, (name, error, functions) in zip(found, MISTAKES):
        wanted = [f"{script}: {error}", f"|  Callback: {name}"]
        if script.endswith("-d3"):
            wanted += [f"|  #{i} {f}" for i, f in enumerate(functions)]
            first = next((l for l in one.split("|") if l.startswith("  #0 ")), "")
            if not first.endswith(f"at mistakes.pwn:{line[name]}"):
                bad.append(f"{name}: wrong line, expected {line[name]}: {first}")
        elif "#0" in one:
            bad.append(f"{name}: functions without debug information")
        bad += [f"{name}: missing {w!r}" for w in wanted if w not in one]
    for l in ("BothEnds is fine", "OuterCall goes on", "OuterRemote goes on", "MiddleCall goes on", "TopCall goes on"):
        if text.count(l) != (2 if l.startswith("Both") else 1):
            bad.append(f"the script should have printed: {l}")
    if "not reached" in text:
        bad.append("a function went on after its error")
    print(f"mistakes, {script}, {label}: {'FAILED' if bad else f'ok, {len(found)} reports'}", flush=True)
    if bad:
        print("\n".join([*bad, "report:", *report(text)]))
    return bool(bad)


# What dropin.pwn has to print: the texts for scripts are laid out like the crashdetect plugin's. "~" is an address.
HANDLER = "OnRuntimeError {0}, suppress 0|OnRuntimeError: GetBacktrace returned 1|AMX backtrace:|#0 native GetBacktrace () in pawn2native-crashdetect|" \
    "#1 ~ in Show (what[]=@~ \"OnRuntimeError\") at dropin.pwn:41|#2 ~ in public OnRuntimeError (code={0}, &bool:suppress=@~ false) at dropin.pwn:65|"
DROPIN = [
    "flags 3, long call time 50000|Info goes on",
    "Inner: GetBacktrace returned 1|AMX backtrace:|#0 native GetBacktrace () in pawn2native-crashdetect|#1 ~ in Show (what[]=@~ \"Inner\") at dropin.pwn:41|"
    "#2 ~ in Inner (value=5, name[]=@~ \"Bob\", Float:part=1.500000) at dropin.pwn:45|#3 ~ in Outer (value=4) at dropin.pwn:46|#4 ~ in public Backtraces () at dropin.pwn:81|"
    "[crashdetect] AMX backtrace:|[crashdetect] #0 native PrintBacktrace () in pawn2native-crashdetect|[crashdetect] #1 ~ in Inner (value=5, name[]=@~ \"Bob\", Float:part=1.500000) at dropin.pwn:45|",
    "#2 ~ in InPawn (value=8) at dropin.pwn:54|#3 ~ in CallsPawn (value=8) at dropin.pwn:57|#4 ~ in public Backtraces () at dropin.pwn:82|",
    "#2 ~ in public FromNative (n=3) at dropin.pwn:60|#3 native CallLocalFunction () in Pawn|#4 ~ in public Backtraces () at dropin.pwn:83|",
    "small: 1|small is \"AMX backtrace:|#0 n\", 19 letters|GetNativeBacktrace: 1|has text: 1|before PrintNativeBacktrace|[crashdetect] Native backtrace:|after PrintNativeBacktrace|",
    "old names: 1|",
    "|Plain|" + HANDLER.format(4) + "#3 ~ in Read (i=50) at dropin.pwn:36|#4 ~ in public Plain () at dropin.pwn:71|[crashdetect] Error in dropin-d3: array index out of bounds|",
    "|Hidden|" + HANDLER.format(4) + "#3 ~ in Read (i=51) at dropin.pwn:36|#4 ~ in public Hidden () at dropin.pwn:72|Division|",
    HANDLER.format(11) + "#3 ~ in Divide (a=7, b=0) at dropin.pwn:37|#4 ~ in public Division () at dropin.pwn:73|[crashdetect] Error in dropin-d3: division by zero|",
    "|Recursion|" + HANDLER.format(3), "[crashdetect] Error in dropin-d3: out of stack memory",
    "|Nested|Plain|" + HANDLER.format(4) + "#3 ~ in Read (i=50) at dropin.pwn:36|#4 ~ in public Plain () at dropin.pwn:71|#5 native CallLocalFunction () in Pawn|"
    "#6 ~ in public Nested () at dropin.pwn:76|[crashdetect] Error in dropin-d3: array index out of bounds|",
    "|Nested goes on|Again|" + HANDLER.format(4) + "#3 ~ in Read (i=52) at dropin.pwn:36|#4 ~ in public Again () at dropin.pwn:77|an error in OnRuntimeError|"
    "[crashdetect] Error in dropin-d3: array index out of bounds|[crashdetect]   Index 77, but",
]
DROPIN_D0 = ["#2 ~ in ?? (5, 244, 1069547520) in dropin-d0.amx|#3 ~ in ?? (4) in dropin-d0.amx|#4 ~ in public Backtraces () in dropin-d0.amx|",
             "#3 ~ in ?? (7, 0) in dropin-d0.amx|#4 ~ in public Division () in dropin-d0.amx|[crashdetect] Error in dropin-d0: division by zero|"]


def dropin(name, texts):
    """OnRuntimeError and the backtrace functions, the same for Pawn and compiled."""
    bad, seen = 0, []
    for label, text in texts:
        lines = [l for l in text[text.find("flags "):].splitlines() if not l.startswith(("[pawn2native]", "SetTimer(")) and "+0x" not in l]
        joined = "|".join(lines)
        for pattern, new in ((r"(#\d+ |@)[0-9a-f]{8}", r"\1~"), (r", length \d+", ""), (r"\.(so|dll)\b", ""), (r":\d+-\d+, exact line not known", ":82")):
            joined = re.sub(pattern, new, joined)
        missing = [e for e in (DROPIN if name.endswith("d3") else DROPIN_D0) if e not in joined]
        if "DROPIN done" not in joined or name.endswith("d3") and "not reached" in joined:
            missing.append("the end of the script, or it went on after an error")
        # After endless recursion the depth differs by one.
        seen.append([l for l in joined.split("|") if "Forever" not in l and "more ..." not in l and not re.search(r"\?\? \(\d+\)", l)])
        differ = [l for l in difflib.ndiff(seen[0], seen[-1]) if l[0] in "+-"]
        print(f"{name}, {label}: {'FAILED' if missing or differ else 'ok'}", flush=True)
        if missing or differ:
            print("\n".join(["missing:", *missing, "different from Pawn:", *differ]))
            bad += 1
    return bad


def slow(label, text, also=()):
    lines = report(text)
    names = [re.match(r"Slow callback: (\w+) in slow-d1 took (\d+\.\d) ms$", l) for l in lines if l.startswith("Slow callback")]
    first = {m[1]: float(m[2]) for m in names[::-1] if m}
    order = [m[1] for m in names if m and (m[1] != "Almost" or "Almost took too long" not in text)]
    ok = all(names) and order == ["SlowAlone", "SlowNatives", "SlowOuter", "SlowError", "SlowSum", "SlowOften", "SlowOften"] and \
        sum(l == "Error in slow-d1: array index out of bounds" for l in lines) == 1 and "not reached" not in text and \
        all(20 <= ms < 100 for ms in first.values()) and sum("of that in SlowInner in slow-d1" in l for l in lines) == 1 and \
        sum("of that in" in l for l in lines) == 1 and any("more times since the last warning" in l for l in lines) and "SLOW done" in text
    print(f"slow callbacks, {label}: {'ok' if ok else 'FAILED'}", flush=True)
    if not ok:
        print("\n".join(lines))
    return not ok


def frozen(name, label, text):
    """The warnings of frozen.pwn, whose last callback never ends."""
    joined = "|".join(report(text))
    busy = lambda what: rf"This is taking too long, is the server frozen\? Busy for \d\.\d s, now with {what} in {name}"
    d3 = name.endswith("d3")
    lines = r" at frozen\.pwn:(9|7-10, exact line not known)(\|     start=\d+)?"
    calls = r"(\|  Last native called: GetTickCount)?"
    goes = r".*\|The server goes on, after (1\.[3-9]|[2-9]\.\d) s\|"
    pattern = busy("OnGameModeInit") + calls + (r"\|  #0 Busy \(ms=1300, name=\"start\"\)" + lines + r"\|  #1 OnGameModeInit \(\) at frozen\.pwn:30" if d3 else "") + goes
    pattern += busy("Outer") + rf"\|  Callback: Long in {name}" + calls
    pattern += (r"\|  #0 Busy \(ms=1300, name=\"Bob\"\)" + lines + r"\|  #1 Long \(ms=1300\) at frozen\.pwn:11" if d3 else "") + rf"\|  Called by Outer in {name}" + goes
    pattern += busy("Endless")
    if d3 and label == "Pawn":
        pattern += r"\|  #0 Stuck \(step=3\) at frozen\.pwn:(1[5-9]|2[0-3])(, exact line not known|-23, exact line not known)?(\|     count=-?\d+)?\|  #1 Endless \(\) at frozen\.pwn:25"
    elif d3 and not WINDOWS:  # compiled functions have no names on Windows
        pattern += r"\|  #0 Stuck at frozen\.pwn:15-23, exact line not known"
    ok = re.match(pattern, joined) and "with Fine" not in joined and "not reached" not in text and joined.count("goes on") == 2
    print(f"frozen server, {name}, {label}: {'ok' if ok else 'FAILED'}", flush=True)
    if not ok:
        print("\n".join(joined.split("|")))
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
    for name in ("mistakes-d3", "mistakes-d1"):  # not -d0: with that, Pawn doesn't check indexes at all
        for label, script in (("Pawn", None), ("compiled", work / "plain" / (name + EXT))):
            bad += mistakes(label, name, serve(server, work, name, "MISTAKES done", loader if script else None, script, components=[component]))
    for name in ("dropin-d3", "dropin-d0"):
        bad += dropin(name, [(label, serve(server, work, name, "DROPIN done", loader if script else None, script, components=[component], settings={"slow_callback_ms": 50}))
                             for label, script in (("Pawn", None), ("compiled", work / "plain" / (name + EXT)))])
    for name in ("frozen-d3", "frozen-d0"):
        for label, script in (("Pawn", None), ("compiled", work / "plain" / (name + EXT))):
            bad += frozen(name, label, serve(server, work, name, "now with Endless", loader if script else None, script, components=[component], settings={"frozen_callback_ms": 500}))
    for label, script in (("Pawn", None), ("compiled", work / "plain" / ("slow-d1" + EXT))):
        bad += slow(label, serve(server, work, "slow-d1", "SLOW done", loader if script else None, script, components=[component], settings={"slow_callback_ms": 20}))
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
        # A crash in libc on another thread, called by code that says nothing about how it uses the stack
        subprocess.run(["g++", "-m32", "-shared", "-fPIC", "-nostdlib", "-ffreestanding", "-O1", "-fomit-frame-pointer", "-fno-asynchronous-unwind-tables", "-fno-exceptions",
                        str(HERE / "crash-plugin.cpp"), "-o", str(plugin)], check=True)
        for kind in "12":
            os.environ["CRASH_THREAD"] = kind
            lines = report(serve(copy, work, "crash-d3", "(waits for the end)", components=[component], plugins=[plugin]))
            del os.environ["CRASH_THREAD"]
            empty = [l for l in lines if "+0x0 " in l or "unknown code" in l]
            bad += check(f"crash on another thread {kind}", lines + [f"empty: {len(empty)}"], CRASH_THREAD)
    return bad


if __name__ == "__main__":
    if len(sys.argv) < 5 and "build" not in sys.argv:
        sys.exit(__doc__)
    if sys.argv[1] == "build":
        build(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), sys.argv[4] if len(sys.argv) > 4 else "windows" if WINDOWS else "linux")
    else:
        sys.exit(main())
