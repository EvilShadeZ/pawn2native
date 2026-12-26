#!/usr/bin/env python3
"""Fails when the part that the loader and compiled scripts share has changed, but the loader that scripts need (PAWN2NATIVE_API
in src/script_api.h) has not. Without a new number, an old loader would try to use a new script.

Checked are src/script_api.h and the functions that scripts export for the loader. Comments and spacing don't count, and
neither do other changes to the loader or the compiler. What those functions do can't be checked: raise the number
yourself when that changes in a way that older loaders can't handle.

It also fails when the loader stops running older scripts, and for a release when the tag and the version in the code differ.
"""
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"
OPTIONAL = "pawn2native_direct"  # see src/direct.h: loader and scripts work with or without it, in every combination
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
    parts += sorted(e for e in re.findall(r'extern"C"EXPORT([^{;]*)', plain(plugin)) if OPTIONAL not in e)
    parts += sorted(set(re.findall(r'findSymbol\(library,"(\w+)"', plain(loader))) - {OPTIONAL})
    return number, hashlib.sha256("\n".join(parts).encode()).hexdigest()[:16]


def problem(number, found, oldest, version, known=KNOWN):
    if oldest != min(known):
        return f"The loader runs scripts from {oldest} on (OLDEST in src/loader.cpp), but KNOWN in tests/api_version.py starts at {min(known)}"
    if not max(known) <= number <= version:
        return f"Scripts need loader {number} (PAWN2NATIVE_API). That has to be from {max(known)}, used already, to {version}, the loader's VERSION"
    if number not in known:
        return f"Scripts need loader {number} now. Add this line to KNOWN in tests/api_version.py:\n    {number}: \"{found}\","
    if known[number] != found:
        return (f"The part shared by the loader and compiled scripts has changed, but scripts still say that they need loader {number}.\n"
                f"Raise VERSION in src/loader.cpp if loader {version} is released already, and set PAWN2NATIVE_API in src/script_api.h to it.")
    return None


def release(tag, number, version):
    """The compiler (tag v1.2.3) and the server components (tag loader-4) have their own releases."""
    if tag.startswith("loader-"):
        crashdetect = re.search(r"SemanticVersion\((\d+), 0, 0, 0\)", (SRC / "crashdetect.cpp").read_text())[1]
        return None if tag == f"loader-{version}" == f"loader-{crashdetect}" else f"This is release {tag}, but the loader is {version} and crashdetect {crashdetect}"
    compiler = re.search(r'^VERSION = "(.*?)"', (SRC.parent / "pawn2native.py").read_text(), re.M)[1]
    if f"v{compiler}" != tag:
        return f"This is release {tag}, but pawn2native.py says {compiler}"
    released = subprocess.run(["git", "tag", "--list", "loader-*"], cwd=SRC, check=True, stdout=subprocess.PIPE, text=True).stdout.split()
    if number > 3 and f"loader-{number}" not in released:  # 3 is in the releases up to v0.6.0
        return f"Scripts need loader {number}, which isn't released yet. Release it first"
    return None


if __name__ == "__main__":
    api, plugin, loader = ((SRC / f).read_text() for f in ("script_api.h", "plugin.cpp", "loader.cpp"))
    number, found = shared(api, plugin, loader)
    oldest, version = (int(re.search(rf"int {n} = (\d+)", loader)[1]) for n in ("OLDEST", "VERSION"))
    error = problem(number, found, oldest, version)
    if not error and os.environ.get("GITHUB_REF_TYPE") == "tag":
        error = release(os.environ["GITHUB_REF_NAME"], number, version)
    if error:
        sys.exit(error)
    print(f"loader {version} runs scripts that need loader {oldest} to {version}. New scripts need loader {number}")
