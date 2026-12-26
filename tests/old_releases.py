#!/usr/bin/env python3
"""Scripts that were compiled with older releases have to run on the new loader. Compares them with Pawn, using each
release's own compiler and its own test scripts. Linux or Windows.

  python3 old_releases.py build server-folder work-folder [linux|windows]    compile them, needs git and the release tags
  python3 old_releases.py run server-folder work-folder loader-component     run and compare them

Tested are the releases in DIFFERENT and the newest one. $RELEASES can name others ("v0.4.0 v0.5.0"), or "all".
"""
import concurrent.futures as cf
import io
import os
import subprocess
import sys
import tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


# The first releases whose scripts offered something new to the loader: the script itself, start, watch and direct.
# 0.1.0 is too old, see OLDEST_API in src/loader.cpp.
DIFFERENT = ["v0.2.0", "v0.3.0", "v0.4.1", "v0.6.0"]


def releases():
    wanted = os.environ.get("RELEASES", "")
    if wanted not in ("", "all"):
        return wanted.split()
    tags = subprocess.run(["git", "tag", "--list", "v*", "--sort=version:refname"], cwd=HERE, check=True, stdout=subprocess.PIPE, text=True).stdout.split()
    if wanted == "all" or not tags:
        return [t for t in tags if t != "v0.1.0"]
    return list(dict.fromkeys([*DIFFERENT, tags[-1]]))


# Runs one part of a release's own tests/compare.py, but not its checks for a wrong number: those are about its own loader.
RUN = """
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import compare
server, work, loader = map(Path, sys.argv[2:])
sys.exit(compare.compare(server, work, loader) + compare.changed(server, work, loader))
"""


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    server, work = Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    env = {k: v for k, v in os.environ.items() if k != "PAWN2NATIVE"}  # each release uses its own compiler
    if sys.argv[1] == "build":
        tags = releases()
        if not tags:
            sys.exit("no release tags here, get them with: git fetch --tags")
        for i, tag in enumerate(tags):
            print(f"== {tag}", flush=True)
            code = subprocess.run(["git", "archive", tag], cwd=HERE.parent, check=True, stdout=subprocess.PIPE).stdout
            with tarfile.open(fileobj=io.BytesIO(code)) as tar:
                tar.extractall(work / tag / "source")
            script = work / tag / "source/tests/compare.py"
            script.write_text(script.read_text().replace("17794", str(17800 + i)))  # its server's port, so that they can run at the same time
            target = sys.argv[4:] or ["windows" if os.name == "nt" else "linux"]
            subprocess.run([sys.executable, "-B", str(script), "build", str(server), str(work / tag / "out"), *target],
                           check=True, env=env)
    else:
        loader = Path(sys.argv[4]).resolve()
        found = sorted(f.name for f in work.glob("v*") if (f / "out").is_dir())
        if not found:
            sys.exit(f"nothing was built in {work}")
        def run(tag):
            return subprocess.run([sys.executable, "-B", "-c", RUN, str(work / tag / "source/tests"), str(server), str(work / tag / "out"), str(loader)],
                                  env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        bad = []
        with cf.ThreadPoolExecutor(4) as pool:
            for tag, r in zip(found, pool.map(run, found)):
                print(f"== {tag}\n{r.stdout}", end="", flush=True)
                bad += [tag] * (r.returncode != 0)
        sys.exit("FAILED: " + ", ".join(bad) if bad else 0)
