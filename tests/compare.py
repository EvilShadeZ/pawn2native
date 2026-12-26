#!/usr/bin/env python3
"""Runs the test scripts on a real open.mp server, as Pawn and compiled, and compares the output. Linux or Windows.

  python3 compare.py build server-folder work-folder [linux|windows]    compile the scripts
  python3 compare.py run server-folder work-folder loader-component     run and compare them

The server is copied to the work folder and only listens on 127.0.0.1. With DIRECT=0 in the environment, direct_callbacks
is off. That goes for reports.py and ysi_tests/run.py too.
"""
import difflib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
PAWN2NATIVE = [os.environ["PAWN2NATIVE"]] if "PAWN2NATIVE" in os.environ else [sys.executable, "-B", str(HERE.parent / "pawn2native.py")]  # to test a single file
WINDOWS = os.name == "nt"
EXT = ".dll" if WINDOWS else ".so"
# script: first line, last line of its own output
TESTS = {"test": ("hello from pawn", "before bad index"), "tricks": ("tricks start", "tricks end"),
         "rewrite": ("rewrite start", "before bad index"), "server": ("server start", "before bad index"),
         "errors": ("Bounds", "ERRORS done 1"),
         "opcodes": ("opcodes start", "opcodes end"), "changes": ("changes start", "changes end"),
         "strings": ("strings start", "strings end"), "maths": ("maths start", "Native function failed"), "nested": ("nested start", "nested end"),
         "address": ("address start", "before bad index"), "address-sleep": ("sleep start", "sleep end")}


SLOW = ("maths", "strings")  # these are also built with --slow-maths and --slow-strings


def build(server, work, target):
    qawno = server / "qawno"
    env = dict(os.environ, LD_LIBRARY_PATH=str(qawno))
    for name in [*TESTS, "empty", "version", "changed"]:
        source = HERE.parent / "empty.pwn" if name == "empty" else HERE / f"{'version' if name == 'changed' else name}.pwn"
        cmd = [qawno / ("pawncc.exe" if WINDOWS else "pawncc"), source, f"-i{qawno / 'include'}", f"-o{work / name}", "-;+", "-(+", "-d2"] + ["VERSION=2"] * (name == "changed")
        r = subprocess.run([str(c) for c in cmd], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if not (work / f"{name}.amx").exists():
            sys.exit(r.stdout)
        if name not in ("empty", "changed"):
            ext = ".dll" if target == "windows" else ".so"
            # Both at the same time, they must not get in each other's way.
            labels = {"plain": [], "embed": ["--embed"], **({"slow": [f"--slow-{name}"]} if name in SLOW else {})}
            running = [subprocess.Popen([*PAWN2NATIVE, str(work / f"{name}.amx"), "--target", target,
                                         "-o", str(work / label / (name + ext))] + options,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for label, options in labels.items()]
            for p in running:
                out = p.communicate()[0]
                print(out, end="", flush=True)
                if p.returncode:
                    sys.exit(f"{name}: the build failed")
                if name.startswith("address") and "left interpreted: 0 functions" not in out:
                    sys.exit(f"{name}: calls by address stayed in Pawn")
    maths_calls(work)
    string_calls(work)
    other_versions(work, target)


def maths_calls(work):
    """With --slow-maths every maths native has to be called, as often as in the Pawn code. Otherwise none, except the two that can fail, for their error."""
    sys.path.insert(0, str(HERE.parent / "src"))
    from amx2cpp import FAST_MATHS, FLOAT_INLINE, Amx, decode
    amx = Amx(str(work / "maths.amx"))
    natives = [n[0] for n in amx.natives]
    every = {*FAST_MATHS, *FLOAT_INLINE}
    if every - set(natives):
        sys.exit(f"tests/maths.pwn doesn't use {every - set(natives)}")
    pawn = {n: 0 for n in every}
    for _, name, args in decode(amx.code):
        if name in ("sysreq.c", "sysreq.n") and natives[args[0]] in every:
            pawn[natives[args[0]]] += 1
    basic, none = set(FLOAT_INLINE), set()
    for options, called in (([], none), (["--slow-maths"], every), (["--fast-maths"], none), (["--no-inline-floats"], every),
                            (["--no-inline-floats", "--fast-maths"], basic)):
        code = work / "calls.cpp"
        subprocess.run([sys.executable, "-B", str(HERE.parent / "src/amx2cpp.py"), str(work / "maths.amx"), str(code), "--plugin", *options],
                       check=True, stdout=subprocess.DEVNULL)
        text = "".join(f.read_text() for f in work.glob("calls*.cpp"))
        for f in work.glob("calls*"):
            f.unlink()
        for n in every:
            found = len(re.findall(rf"pri=sysreq\({natives.index(n)},", text))
            if found != (pawn[n] if n in called or n in ("clamp", "floatlog") else 0):
                sys.exit(f"maths {options}: {found} calls of {n}, Pawn has {pawn[n]}")
        print(f"maths {' '.join(options) or 'by default'}: calls {len(called)} of {len(every)} maths natives", flush=True)


def string_calls(work):
    """The string natives are built in, and not with --slow-strings."""
    for options, count in ([], 1), (["--slow-strings"], 0):
        code = work / "calls.cpp"
        subprocess.run([sys.executable, "-B", str(HERE.parent / "src/amx2cpp.py"), str(work / "strings.amx"), str(code), "--plugin", *options],
                       check=True, stdout=subprocess.DEVNULL)
        text = code.read_text()
        code.unlink()
        if any((f"{name}(M(stk+4)" in text) != count for name in ("text_length", "text_compare", "text_find")):
            sys.exit(f"strings {options}: not the calls that were expected")


def other_versions(work, target):
    """The version script with a number too low and one too high for the loader, and one that expects a newer loader but can do without."""
    if "PAWN2NATIVE" in os.environ:
        return  # a single file can't be changed
    header = (HERE.parent / "src/script_api.h").read_text()
    number = int(re.search(r"PAWN2NATIVE_API = (\d+)", header)[1])
    oldest = int(re.search(r"int OLDEST = (\d+)", (HERE.parent / "src/loader.cpp").read_text())[1])
    direct = (HERE.parent / "src/direct.h").read_text()
    loader = int(re.search(r"LOADER_VERSION = (\d+)", direct)[1])
    for name, other in (("old", oldest - 1), ("new", loader + 1), ("newer", number)):
        copy = work / f"tool-{name}"
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(HERE.parent / "src", copy / "src")
        shutil.copy(HERE.parent / "pawn2native.py", copy)
        (copy / "src/script_api.h").write_text(header.replace(f"PAWN2NATIVE_API = {number}", f"PAWN2NATIVE_API = {other}"))
        if name == "newer":
            (copy / "src/direct.h").write_text(direct.replace(f"LOADER_VERSION = {loader}", f"LOADER_VERSION = {loader + 1}"))
        r = subprocess.run([sys.executable, "-B", str(copy / "pawn2native.py"), str(work / "version.amx"), "--target", target, "--work", str(copy / "work"),
                            "-o", str(work / name / ("version.dll" if target == "windows" else "version.so"))],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(r.stdout, end="", flush=True)
        if r.returncode:
            sys.exit(f"{name} version: the build failed")


def serve(server, work, name, end, loader=None, compiled=None, amx=None, age=0, folder="server", port=int(os.environ.get("PORT", 17794)), side=None, components=(), plugins=(), settings=None):
    run = work / folder
    shutil.rmtree(run, ignore_errors=True)
    shutil.copytree(server, run, ignore=shutil.ignore_patterns("qawno", "*-loader.*", "scripts", "filterscripts", "gamemodes", "plugins"))
    for folder in ("gamemodes", "filterscripts", "scripts"):
        (run / folder).mkdir(exist_ok=True)
    shutil.copy(work / f"{name}.amx", run / "gamemodes")
    if amx:  # a changed script under the original name, this many seconds newer than the compiled one
        target = run / "gamemodes" / "version.amx"
        shutil.copyfile(work / f"{amx}.amx", target)
        os.utime(target, (time.time() + age,) * 2)
    if side:  # a filterscript to load with it
        shutil.copy(work / f"{side}.amx", run / "filterscripts")
    if compiled:
        shutil.copy(loader, run / "components")
        shutil.copy(compiled, run / "scripts")
        if side:
            shutil.copy(compiled.with_name(side + EXT), run / "scripts")
    for file in components:
        shutil.copy(file, run / "components")
    (run / "plugins").mkdir()
    for file in plugins:
        shutil.copy(file, run / "plugins")
    (run / "config.json").write_text(json.dumps({"pawn2native": {**(settings or {}), **({"direct_callbacks": False} if os.environ.get("DIRECT") == "0" else {})},
        "announce": False, "name": "test", "rcon": {"enable": False, "password": "local_test_only"},
        "max_bots": 10, "network": {"bind": "127.0.0.1", "port": port, "use_lan_mode": True},
        "logging": {"enable": True, "file": "log.txt", "use_prefix": False, "use_timestamp": False},
        "pawn": {"main_scripts": [f"{name} 1"], "side_scripts": [f"filterscripts/{side}"] if side else [], "legacy_plugins": [Path(f).stem for f in plugins]}}))
    log = run / "log.txt"
    text = ""
    with open(run / "output.txt", "wb") as output:
        p = subprocess.Popen([str(run / ("omp-server.exe" if WINDOWS else "omp-server"))], cwd=run, stdout=output,
                             stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        for _ in range(200):
            time.sleep(0.2)
            text = log.read_text(errors="replace") if log.exists() else ""
            if end in text or p.poll() is not None:
                break
        time.sleep(0.5)
        crashed = p.poll()
        if crashed is None:
            p.kill()
        p.wait()
    if crashed is not None:
        print(f"  the server stopped by itself, code {crashed}\n" + (run / "output.txt").read_text(errors="replace")[-1500:])
    return log.read_text(errors="replace") if log.exists() else text


def own_lines(text, start, end):
    lines = [l for l in text.splitlines() if l.strip()]
    if start not in [l.strip()[:len(start)] for l in lines]:
        return []
    first = next(i for i, l in enumerate(lines) if l.strip().startswith(start))
    last = next((i for i, l in enumerate(lines) if l.strip().startswith(end)), len(lines))
    return [l for l in lines[first:last + 1] if not l.startswith(("TIME", "[pawn2native]", "[crashdetect]", "Legacy Network"))]


def compare(server, work, loader):
    bad = 0
    for name, (start, end) in TESTS.items():
        expected = own_lines(serve(server, work, name, end), start, end)
        if not expected or not expected[-1].startswith(end):
            sys.exit(f"{name}: the Pawn version did not finish")
        for label, script in (("plain", name), ("embed", "empty"), ("slow", name)):
            if label == "slow" and name not in SLOW:
                continue
            if (name, label) == ("changes", "embed"):
                continue  # looks for Pawn code that --embed leaves out
            text = serve(server, work, script, end, loader, work / label / (name + EXT))
            ok = "compiled code active" in text and own_lines(text, start, end) == expected
            bad += not ok
            print(f"{name}, {label}: {'same output, ' + str(len(expected)) + ' lines' if ok else 'FAILED'}", flush=True)
            if not ok:
                print("\n".join(difflib.unified_diff(expected, own_lines(text, start, end), "Pawn", "compiled", n=0, lineterm="")))
                print(text[-3000:])
    return bad


def changed(server, work, loader):
    """A changed .amx has to run as normal Pawn, and an unchanged or older one compiled."""
    bad = 0
    for label, script, amx, age, version, active in (
            ("plain, unchanged", "version", "version", 60, 1, True), ("plain, changed", "version", "changed", 60, 2, False),
            ("embed, newer", "empty", "changed", 60, 2, False), ("embed, older", "empty", "changed", -3600, 1, True),
            ("embed, newer but the same", "empty", "version", 60, 1, True)):
        text = serve(server, work, script, "version end", loader, work / label.split(",")[0] / ("version" + EXT), amx, age)
        ok = f"version {version}\n" in text.replace("\r", "") and ("compiled code active" in text) == active
        bad += not ok
        print(f"version, {label}: {'ok' if ok else 'FAILED'}", flush=True)
        if not ok:
            print(text[-3000:])
    return bad


def mismatched(server, work, loader):
    """A script for another loader version, or a library that isn't a script, is reported and the .amx runs as Pawn. One that only expects a newer loader runs."""
    bad = 0
    for label, compiled, message in (("made for a newer loader", work / "newer" / f"version{EXT}", f"version{EXT} was made for a newer loader. Trying it anyway"),
                                     ("script too old", work / "old" / f"version{EXT}", "THIS COMPILED SCRIPT IS TOO OLD FOR YOUR LOADER:  version" + EXT),
                                     ("loader too old", work / "new" / f"version{EXT}", "YOUR LOADER IS TOO OLD FOR THIS SCRIPT:  version" + EXT),
                                     ("not a script", server / "components" / f"Actors{EXT}", f"Actors{EXT} isn't a script compiled by pawn2native")):
        if not compiled.exists():
            print(f"version, {label}: skipped")
            continue
        text = serve(server, work, "version", "version end", loader, compiled)
        ok = message in text and "version 1\n" in text.replace("\r", "") and ("compiled code active" in text) == ("Trying it" in message)
        bad += not ok
        print(f"version, {label}: {'ok' if ok else 'FAILED'}", flush=True)
        if not ok:
            print(text[-3000:])
    return bad


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    folder, out = Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if sys.argv[1] == "build":
        build(folder, out, sys.argv[4] if len(sys.argv) > 4 else "windows" if WINDOWS else "linux")
    else:
        component = Path(sys.argv[4]).resolve()
        sys.exit(compare(folder, out, component) + changed(folder, out, component) + mismatched(folder, out, component))
