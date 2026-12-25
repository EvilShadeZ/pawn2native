#!/usr/bin/env python3
"""Make a copy of an .amx whose compiled functions are wiped, to prove the component runs them.

Usage: python3 hollow.py in.amx out.amx [--pauses=native,native]
Data, publics and natives stay. Every wiped function stops the script with error 26 if the
interpreter ever runs it. Functions the component leaves interpreted stay.
Also used to pack the script into the component. Does not change the input.
"""
import struct
import sys

from amx2cpp import Amx, analyse, moves_heap, read_pauses, redirect_size, rewrites_itself

HALT, NOP, ERROR = 120, 134, 26


def compact(cells):
    """Compact encoding, the reverse of amx2cpp.expand."""
    known, out = {}, []
    for c in cells:
        e = known.get(c)
        if e is None:
            v = c - (1 << 32) if c >> 31 else c
            parts = [v & 0x7F]
            while not -64 <= v <= 63:
                v >>= 7
                parts.append(v & 0x7F | 0x80)
            e = known[c] = bytes(reversed(parts))
        out.append(e)
    return b"".join(out)


def main():
    src, dst = sys.argv[1:3]
    amx = Amx(src)
    read_pauses(sys.argv)
    if rewrites_itself(amx):
        sys.exit("--embed does not work with YSI: it reads and rewrites the Pawn code while the script starts. Build without it")
    ins, funcs, _, _, _, size, calls, reason, reach, threads = analyse(amx)
    keep = set(reason)
    names = {a: n for n, a in amx.publics}
    print("left interpreted by the component:", len(keep), sorted(names.get(k, hex(k)) for k in keep))
    keep |= {f for f, body in funcs if moves_heap(body) and f not in names and f != amx.main}
    keep |= reach | threads  # they continue in Pawn after a pause, or run as Pawn on a PawnPlus thread
    first = {}
    for a, n, _ in ins:
        first.setdefault(n, a)
    keep |= {a for a in size if size[a] < redirect_size(ins)}  # too small to redirect
    # The component copies these three instructions, so the first of each must survive.
    spare = {first.get(n) for n in ("proc", "sysreq.c", "sysreq.n", "retn")}
    code, wiped = list(amx.code), 0
    for s, b in funcs:
        if s in keep:
            continue
        for a, n, x in b:
            if n in ("proc", "bounds") or a in spare:  # a failed bounds check is run again to report it
                continue
            p, cells = a // 4, 1 + len(x)
            code[p:p + cells] = [HALT, ERROR] * (cells // 2) + [NOP] * (cells % 2)
            wiped += 1
    raw = open(src, "rb").read()
    cod, = struct.unpack_from("<i", raw, 12)
    head = bytearray(raw[:cod])
    flags, = struct.unpack_from("<h", head, 8)
    body = compact(code + amx.data)
    struct.pack_into("<i", head, 0, cod + len(body))
    struct.pack_into("<h", head, 8, flags & ~2 | 4)  # compact, no debug information
    open(dst, "wb").write(bytes(head) + body)
    keep &= {f[0] for f in funcs}
    print(f"wiped {len(funcs) - len(keep)} of {len(funcs)} functions ({wiped} of {len(ins)} instructions), kept {len(keep)}")


if __name__ == "__main__":
    main()
