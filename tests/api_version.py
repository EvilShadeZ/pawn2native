#!/usr/bin/env python3
"""Fails when the part that the loader and compiled scripts share has changed, but its number (PAWN2NATIVE_API in
src/script_api.h) has not. Without a new number, an old loader would try to use a new script or the other way round.

Checked are src/script_api.h and the functions that scripts export for the loader. Comments and spacing don't count, and
neither do other changes to the loader or the compiler. What those functions do can't be checked: raise the number
yourself when that changes in a way that older files can't handle.

It also fails when the loader stops running scripts with an older number, and for a release (a tag like v1.2.3) when the
loader or crashdetect still has another version.
"""
import hashlib
import os
import re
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


def problem(number, found, oldest, known=KNOWN):
    if oldest != min(known):
        return f"The loader runs scripts from number {oldest} on (OLDEST_API in src/loader.cpp), but KNOWN in tests/api_version.py starts at {min(known)}"
    if number < max(known):
        return f"PAWN2NATIVE_API went back to {number}, but {max(known)} was used already"
    if number not in known:
        return f"PAWN2NATIVE_API is now {number}. Add this line to KNOWN in tests/api_version.py:\n    {number}: \"{found}\","
    if known[number] != found:
        return (f"The part shared by the loader and compiled scripts has changed, but PAWN2NATIVE_API is still {number}.\n"
                f"Raise it to {number + 1} in src/script_api.h, and add this line to KNOWN in tests/api_version.py:\n    {number + 1}: \"{found}\",")
    return None


def release(tag, loader, crashdetect):
    """Whether both components have the version of this tag."""
    for name, text, pattern in (("loader", loader, r"VERSION\[\] = \{ (\d+), (\d+), (\d+) \}"),
                                ("crashdetect", crashdetect, r"SemanticVersion\((\d+), (\d+), (\d+), 0\)")):
        version = "v" + ".".join(re.search(pattern, text).groups())
        if version != tag:
            return f"This is release {tag}, but src/{name}.cpp says {version}"
    return None


if __name__ == "__main__":
    api, plugin, loader, crashdetect = ((SRC / f).read_text() for f in ("script_api.h", "plugin.cpp", "loader.cpp", "crashdetect.cpp"))
    number, found = shared(api, plugin, loader)
    oldest = int(re.search(r"OLDEST_API = (\d+)", loader)[1])
    error = problem(number, found, oldest)
    if not error and os.environ.get("GITHUB_REF_TYPE") == "tag":
        error = release(os.environ["GITHUB_REF_NAME"], loader, crashdetect)
    if error:
        sys.exit(error)
    print(f"loader and scripts: number {number}, unchanged. The loader runs {oldest} to {number}")
