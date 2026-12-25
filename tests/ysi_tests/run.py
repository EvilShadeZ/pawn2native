#!/usr/bin/env python3
"""Runs the YSI test scripts in this folder on a real open.mp server, as Pawn and compiled. Linux or Windows.

  python3 run.py build server-folder work-folder YSI-folder [linux|windows]    compile the scripts
  python3 run.py run server-folder work-folder loader-component                run and compare them

YSI-folder is YSI 5.10 with its submodules: git clone --recursive https://github.com/pawn-lang/YSI-Includes
The scripts are small and check every answer themselves, so they don't depend on the tests that come with YSI.
y_text is not covered, it does not compile in that version of YSI.
The server is copied to the work folder and only listens on 127.0.0.1.
"""
import concurrent.futures as cf
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from compare import EXT, WINDOWS, own_lines, serve  # noqa: E402

SCRIPTS = sorted(p.stem for p in HERE.glob("*.pwn"))
SIDE = {"pair": "pair_side"}  # a filterscript that runs together with a test
TESTS = [s for s in SCRIPTS if s not in SIDE.values()]

PAWN2NATIVE = [os.environ["PAWN2NATIVE"]] if "PAWN2NATIVE" in os.environ else [sys.executable, "-B", str(HERE.parents[1] / "pawn2native.py")]

def build(server, work, target, ysi):
    qawno = server / "qawno"

    def one(name):
        amx = work / f"{name}.amx"
        amx.unlink(missing_ok=True)
        r = subprocess.run([str(c) for c in (qawno / ("pawncc.exe" if WINDOWS else "pawncc"), HERE / f"{name}.pwn", f"-i{qawno / 'include'}",
                                             f"-i{ysi}", f"-i{HERE}", f"-o{amx}", "-;+", "-(+", "-Z+", "-d2")],
                           env=dict(os.environ, LD_LIBRARY_PATH=str(qawno)), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if not amx.exists():
            sys.exit(f"{name}:\n{r.stdout}")
        cmd = [*PAWN2NATIVE, str(amx), "--jobs", "2", "--target", target,
               "-o", str(amx.with_suffix(".dll" if target == "windows" else ".so"))]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        if subprocess.run([*cmd, "--embed"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0:
            sys.exit(f"{name}: --embed should refuse a script with YSI")
        print(f"built {name}", flush=True)
    with cf.ThreadPoolExecutor(4) as pool:
        list(pool.map(one, SCRIPTS))


def compare(server, work, loader):
    """Each script on its own server, as Pawn and compiled. The answers have to be right too, not only the same."""
    def one(job):
        i, name, compiled = job
        text = serve(server, work, name, "ysi end", loader, compiled and work / (name + EXT),
                     folder=f"server-{name}{'-compiled' * compiled}", port=17800 + i, side=SIDE.get(name))
        return text, [l for l in own_lines(text, "ysi round 1", "ysi end") if not l.startswith("[")]
    jobs = [(i, name, c) for i, (name, c) in enumerate((n, c) for n in TESTS for c in (False, True))]
    with cf.ThreadPoolExecutor(4) as pool:
        results = dict(zip([j[1:] for j in jobs], pool.map(one, jobs)))
    bad = 0
    for name in TESTS:
        (text, pawn), (log, lines) = results[name, False], results[name, True]
        if not pawn or not pawn[-1].endswith(", 0 wrong"):
            print(f"{name}: FAILED as normal Pawn, so the test or YSI is wrong, not pawn2native\n{text[-3000:]}")
            bad += 1
            continue
        ok = lines == pawn and log.split("ysi round 2")[0].count("compiled code active") == 1 + (name in SIDE)
        bad += not ok
        print(f"{name}: {'same output, ' + pawn[-1].split(', ')[1] if ok else 'FAILED'}", flush=True)
        if not ok:
            print(log[-3000:])
    return bad


if __name__ == "__main__":
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    folder, out = Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if sys.argv[1] == "build":
        build(folder, out, sys.argv[5] if len(sys.argv) > 5 else "windows" if WINDOWS else "linux", Path(sys.argv[4]).resolve())
    else:
        sys.exit(compare(folder, out, Path(sys.argv[4]).resolve()))
