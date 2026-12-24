#!/usr/bin/env python3
"""Runs the test scripts on a real open.mp server, as Pawn and compiled, and compares the output. Linux or Windows.

  python3 compare.py build server-folder work-folder [linux|windows]    compile the scripts
  python3 compare.py run server-folder work-folder loader-component     run and compare them

The server is copied to the work folder and only listens on 127.0.0.1.
"""
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
WINDOWS = os.name == "nt"
EXT = ".dll" if WINDOWS else ".so"
# script: first line, last line of its own output
TESTS = {"test": ("hello from pawn", "before bad index"), "tricks": ("tricks start", "tricks end"),
         "rewrite": ("rewrite start", "before bad index"), "server": ("server start", "before bad index")}


def build(server, work, target):
    qawno = server / "qawno"
    env = dict(os.environ, LD_LIBRARY_PATH=str(qawno))
    for name in [*TESTS, "empty"]:
        source = HERE.parent / "empty.pwn" if name == "empty" else HERE / f"{name}.pwn"
        cmd = [qawno / ("pawncc.exe" if WINDOWS else "pawncc"), source, f"-i{qawno / 'include'}", f"-o{work / name}", "-;+", "-(+", "-d2"]
        r = subprocess.run([str(c) for c in cmd], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if not (work / f"{name}.amx").exists():
            sys.exit(r.stdout)
        if name != "empty":
            ext = ".dll" if target == "windows" else ".so"
            for embed in (False, True):
                subprocess.run([sys.executable, "-B", str(HERE.parent / "pawn2native.py"), str(work / f"{name}.amx"), "--target", target,
                                "-o", str(work / ("embed" if embed else "plain") / (name + ext))] + ["--embed"] * embed, check=True)


def serve(server, work, name, end, loader=None, compiled=None):
    run = work / "server"
    shutil.rmtree(run, ignore_errors=True)
    shutil.copytree(server, run, ignore=shutil.ignore_patterns("qawno", "*-loader.*", "scripts", "filterscripts", "gamemodes", "plugins"))
    for folder in ("gamemodes", "scripts"):
        (run / folder).mkdir(exist_ok=True)
    shutil.copy(work / f"{name}.amx", run / "gamemodes")
    if compiled:
        shutil.copy(loader, run / "components")
        shutil.copy(compiled, run / "scripts")
    (run / "config.json").write_text(json.dumps({
        "announce": False, "name": "test", "rcon": {"enable": False, "password": "local_test_only"},
        "network": {"bind": "127.0.0.1", "port": 17794, "use_lan_mode": True},
        "logging": {"enable": True, "file": "log.txt", "use_prefix": False, "use_timestamp": False},
        "pawn": {"main_scripts": [f"{name} 1"], "side_scripts": [], "legacy_plugins": []}}))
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
    return [l for l in lines[first:last + 1] if not l.startswith(("TIME", "[pawn2native]", "Legacy Network"))]


def compare(server, work, loader):
    bad = 0
    for name, (start, end) in TESTS.items():
        expected = own_lines(serve(server, work, name, end), start, end)
        if not expected or not expected[-1].startswith(end):
            sys.exit(f"{name}: the Pawn version did not finish")
        for label, script in (("plain", name), ("embed", "empty")):
            text = serve(server, work, script, end, loader, work / label / (name + EXT))
            ok = "compiled code active" in text and own_lines(text, start, end) == expected
            bad += not ok
            print(f"{name}, {label}: {'same output, ' + str(len(expected)) + ' lines' if ok else 'FAILED'}", flush=True)
            if not ok:
                print(text[-3000:])
    sys.exit(bad)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    folder, out = Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if sys.argv[1] == "build":
        build(folder, out, sys.argv[4] if len(sys.argv) > 4 else "windows" if WINDOWS else "linux")
    else:
        compare(folder, out, Path(sys.argv[4]).resolve())
