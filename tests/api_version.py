#!/usr/bin/env python3
"""Checks the two numbers in every compiled script: the loader it expects (LOADER_VERSION in src/direct.h, the newest one) and the
oldest loader that can run it (PAWN2NATIVE_API in src/script_api.h).

It fails when the part that the loader and compiled scripts share has changed, but the oldest loader has not: an old loader would try
to use a new script. Checked are src/script_api.h and the functions that scripts export for the loader, without comments and spacing.
It also fails when the loader stops running older scripts, and for a release when the tag and the compiler's version differ, or when
the loader has changed without a new number.
"""
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"
OPTIONAL = {"pawn2native_direct", "pawn2native_expects_loader"}  # see src/direct.h: loader and scripts work with or without it, in every combination
# One line for every number that the loader runs, never change an old one: files with that number are on people's servers.
KNOWN = {
    3: "c3f83db184f63d19",
}


def shared(api, plugin, loader):
    """The number, and a fingerprint of everything else that both sides rely on."""
    def plain(text):
        text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", text, flags=re.S)
        return re.sub(r"\s*([^\w\s])\s*", r"\1", " ".join(text.split()))
    api = plain(api)
    number = int(re.search(r"PAWN2NATIVE_API=(\d+)", api)[1])
    parts = [re.sub(r"PAWN2NATIVE_API=\d+", "PAWN2NATIVE_API", api)]
    parts += sorted(e for e in re.findall(r'extern"C"EXPORT([^{;]*)', plain(plugin)) if not any(o in e for o in OPTIONAL))
    parts += sorted(set(re.findall(r'findSymbol\(library,"(\w+)"', plain(loader))) - OPTIONAL)
    return number, hashlib.sha256("\n".join(parts).encode()).hexdigest()[:16]


def problem(number, found, oldest, loader, known=KNOWN):
    if oldest != min(known):
        return f"The loader runs scripts from {oldest} on (OLDEST in src/loader.cpp), but KNOWN in tests/api_version.py starts at {min(known)}"
    if not max(known) <= number <= loader:
        return f"PAWN2NATIVE_API is {number}. It has to be from {max(known)}, used already, to {loader}, the loader's own version"
    if number not in known:
        return f"PAWN2NATIVE_API is now {number}. Add this line to KNOWN in tests/api_version.py:\n    {number}: \"{found}\","
    if known[number] != found:
        return (f"The part shared by the loader and compiled scripts has changed, but scripts still say that loader {number} can run them.\n"
                f"Raise LOADER_VERSION in src/direct.h if loader {loader} is released already, and set PAWN2NATIVE_API in src/script_api.h to it.")
    return None


def release(tag, loader):
    """Every release has the compiler, the loader and crashdetect in it. Only the compiler has the version of the tag."""
    def git(*args):
        return subprocess.run(["git", *args], cwd=SRC, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True).stdout
    compiler = re.search(r'^VERSION = "(.*?)"', (SRC.parent / "pawn2native.py").read_text(), re.M)[1]
    if f"v{compiler}" != tag:
        return f"This is release {tag}, but pawn2native.py says {compiler}"
    tags = git("tag", "--list", "v*", "--sort=version:refname").split()
    before = [t for t in tags if t != tag][-1]
    old = re.search(r"LOADER_VERSION = (\d+)", git("show", f"{before}:src/direct.h"))
    changed = [n for n in ("loader.cpp", "hook.h", "direct.h", "script_api.h") if git("show", f"{before}:src/{n}") != (SRC / n).read_text()]
    if changed and loader <= (int(old[1]) if old else 3):  # up to v0.6.0 it had no number
        return f"The loader has changed since {before} ({', '.join(changed)}). Raise LOADER_VERSION in src/direct.h"
    return None


if __name__ == "__main__":
    api, plugin, code, direct = ((SRC / f).read_text() for f in ("script_api.h", "plugin.cpp", "loader.cpp", "direct.h"))
    number, found = shared(api, plugin, code)
    oldest = int(re.search(r"int OLDEST = (\d+)", code)[1])
    loader = int(re.search(r"LOADER_VERSION = (\d+)", direct)[1])
    error = problem(number, found, oldest, loader)
    if not error and os.environ.get("GITHUB_REF_TYPE") == "tag":
        error = release(os.environ["GITHUB_REF_NAME"], loader)
    if error:
        sys.exit(error)
    print(f"loader {loader}, runs scripts from {oldest} on. New scripts expect loader {loader} and run on {number} or newer")
