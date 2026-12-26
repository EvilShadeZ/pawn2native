#!/usr/bin/env python3
"""Fails when the part that the loader and compiled scripts share has changed, but its number (PAWN2NATIVE_API in
src/script_api.h) has not. Without a new number, an old loader would try to use a new script or the other way round.

Checked are src/script_api.h and the functions that scripts export for the loader. Comments and spacing don't count, and
neither do other changes to the loader or the compiler. What those functions do can't be checked: raise the number
yourself when that changes in a way that older files can't handle.

It also fails when the loader stops running scripts with an older number, and for a release when the tag
and the version in the code differ, see release().
"""
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"
OPTIONAL = {"pawn2native_direct", "pawn2native_needs_loader"}  # see src/direct.h: loader and scripts work with or without it, in every combination
# The first loader version that knew it, and a fingerprint. One line for every number that the loader runs, never change an old one: files with that number are on people's servers.
KNOWN = {
    3: ((0, 2, 0), "c3f83db184f63d19"),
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


def problem(number, found, oldest, needs, loader, known=KNOWN):
    if oldest != min(known):
        return f"The loader runs scripts from number {oldest} on (OLDEST_API in src/loader.cpp), but KNOWN in tests/api_version.py starts at {min(known)}"
    if number < max(known):
        return f"PAWN2NATIVE_API went back to {number}, but {max(known)} was used already"
    if number not in known:
        return f"PAWN2NATIVE_API is now {number}. Add this line to KNOWN in tests/api_version.py:\n    {number}: ({loader}, \"{found}\"),"
    if known[number][1] != found:
        return (f"The part shared by the loader and compiled scripts has changed, but PAWN2NATIVE_API is still {number}.\n"
                f"Raise it to {number + 1} in src/script_api.h, and add this line to KNOWN in tests/api_version.py:\n    {number + 1}: (loader version, \"{found}\"),")
    if not known[number][0] <= needs <= loader:
        return (f"Scripts say that they need loader {needs} (NEEDS_LOADER in src/plugin.cpp). That has to be at least {known[number][0]}, "
                f"the first with number {number}, and not newer than the loader itself, {loader}")
    return None


def release(tag):
    """The compiler (tag v1.2.3) and the server components (tag loader-v1.2.3) have their own releases and versions."""
    def read(name):
        return (SRC / name).read_text()
    components = {name: ".".join(re.search(pattern, read(name)).groups()) for name, pattern in (
        ("loader.cpp", r"VERSION\[\] = \{ (\d+), (\d+), (\d+) \}"), ("crashdetect.cpp", r"SemanticVersion\((\d+), (\d+), (\d+), 0\)"))}
    if tag.startswith("loader-v"):
        return next((f"This is release {tag}, but src/{name} says {v}" for name, v in components.items() if f"loader-v{v}" != tag), None)
    compiler = re.search(r'^VERSION = "(.*?)"', (SRC.parent / "pawn2native.py").read_text(), re.M)[1]
    if f"v{compiler}" != tag:
        return f"This is release {tag}, but pawn2native.py says {compiler}"
    # The compiler has a loader packed in. That has to be a released one, or two different loaders have the same version.
    of = f"loader-v{components['loader.cpp']}"
    for name in ("loader.cpp", "hook.h", "direct.h", "script_api.h"):
        r = subprocess.run(["git", "show", f"{of}:src/{name}"], cwd=SRC, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        if r.returncode:
            return f"The loader packed in has version {of}, which isn't released yet. Release it first"
        if r.stdout != read(name):
            return f"src/{name} has changed since {of}. Raise the loader's version and release it first"
    return None


if __name__ == "__main__":
    api, plugin, loader = ((SRC / f).read_text() for f in ("script_api.h", "plugin.cpp", "loader.cpp"))
    number, found = shared(api, plugin, loader)
    oldest = int(re.search(r"OLDEST_API = (\d+)", loader)[1])
    needs = tuple(map(int, re.search(r"NEEDS_LOADER = LOADER_VERSION\((\d+), (\d+), (\d+)\)", plugin).groups()))
    version = tuple(map(int, re.search(r"VERSION\[\] = \{ (\d+), (\d+), (\d+) \}", loader).groups()))
    error = problem(number, found, oldest, needs, version)
    if not error and os.environ.get("GITHUB_REF_TYPE") == "tag":
        error = release(os.environ["GITHUB_REF_NAME"])
    if error:
        sys.exit(error)
    print(f"loader and scripts: number {number}, unchanged. The loader runs {oldest} to {number}. Scripts need loader {'.'.join(map(str, needs))}")
