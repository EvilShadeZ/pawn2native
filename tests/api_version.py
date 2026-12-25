#!/usr/bin/env python3
"""Fails when the part that the loader and compiled scripts share has changed, but its number (PAWN2NATIVE_API in
src/script_api.h) has not. Without a new number, an old loader would try to use a new script or the other way round.

Checked are src/script_api.h and the functions that scripts export for the loader. Comments and spacing don't count, and
neither do other changes to the loader or the compiler. What those functions do can't be checked: raise the number
yourself when that changes in a way that older files can't handle.
"""
import hashlib
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"
OPTIONAL = "pawn2native_direct"  # see src/direct.h: loader and scripts work with or without it, in every combination
# One line for every number, never change an old one: files with that number are on people's servers.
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


def problem(number, found, known=KNOWN):
    if number < max(known):
        return f"PAWN2NATIVE_API went back to {number}, but {max(known)} was used already"
    if number not in known:
        return f"PAWN2NATIVE_API is now {number}. Add this line to KNOWN in tests/api_version.py:\n    {number}: \"{found}\","
    if known[number] != found:
        return (f"The part shared by the loader and compiled scripts has changed, but PAWN2NATIVE_API is still {number}.\n"
                f"Raise it to {number + 1} in src/script_api.h, and add this line to KNOWN in tests/api_version.py:\n    {number + 1}: \"{found}\",")
    return None


if __name__ == "__main__":
    number, found = shared(*((SRC / f).read_text() for f in ("script_api.h", "plugin.cpp", "loader.cpp")))
    error = problem(number, found)
    if error:
        sys.exit(error)
    print(f"loader and scripts: version {number}, unchanged")
