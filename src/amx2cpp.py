#!/usr/bin/env python3
"""Proof of concept: translate a compiled Pawn .amx (file version 8, 32-bit cells) to C++.

Usage: python3 amx2cpp.py in.amx out.cpp [--slow-maths] [--slow-strings] [--windows] [--pauses=native,native]

Every Pawn function becomes one C++ function. Globals, stack and heap stay in one
AMX-style memory block (D), so all addresses mean the same as in the interpreter.
runtime.h supplies the memory, the native shell and the public lookup.
"""
import re
import struct
import sys

# name:operand count, in opcode order (amx.h)
OPS = """none:0 load.pri:1 load.alt:1 load.s.pri:1 load.s.alt:1 lref.pri:1 lref.alt:1 lref.s.pri:1
lref.s.alt:1 load.i:0 lodb.i:1 const.pri:1 const.alt:1 addr.pri:1 addr.alt:1 stor.pri:1 stor.alt:1
stor.s.pri:1 stor.s.alt:1 sref.pri:1 sref.alt:1 sref.s.pri:1 sref.s.alt:1 stor.i:0 strb.i:1 lidx:0
lidx.b:1 idxaddr:0 idxaddr.b:1 align.pri:1 align.alt:1 lctrl:1 sctrl:1 move.pri:0 move.alt:0 xchg:0
push.pri:0 push.alt:0 push.r:1 push.c:1 push:1 push.s:1 pop.pri:0 pop.alt:0 stack:1 heap:1 proc:0
ret:0 retn:0 call:1 call.pri:0 jump:1 jrel:1 jzer:1 jnz:1 jeq:1 jneq:1 jless:1 jleq:1 jgrtr:1 jgeq:1
jsless:1 jsleq:1 jsgrtr:1 jsgeq:1 shl:0 shr:0 sshr:0 shl.c.pri:1 shl.c.alt:1 shr.c.pri:1 shr.c.alt:1
smul:0 sdiv:0 sdiv.alt:0 umul:0 udiv:0 udiv.alt:0 add:0 sub:0 sub.alt:0 and:0 or:0 xor:0 not:0 neg:0
invert:0 add.c:1 smul.c:1 zero.pri:0 zero.alt:0 zero:1 zero.s:1 sign.pri:0 sign.alt:0 eq:0 neq:0
less:0 leq:0 grtr:0 geq:0 sless:0 sleq:0 sgrtr:0 sgeq:0 eq.c.pri:1 eq.c.alt:1 inc.pri:0 inc.alt:0
inc:1 inc.s:1 inc.i:0 dec.pri:0 dec.alt:0 dec:1 dec.s:1 dec.i:0 movs:1 cmps:1 fill:1 halt:1 bounds:1
sysreq.pri:0 sysreq.c:1 file:0 line:0 symbol:0 srange:0 jump.pri:0 switch:1 casetbl:0 swap.pri:0
swap.alt:0 push.adr:1 nop:0 sysreq.n:2 symtag:0 break:0 push2.c:2 push2:2 push2.s:2 push2.adr:2
push3.c:3 push3:3 push3.s:3 push3.adr:3 push4.c:4 push4:4 push4.s:4 push4.adr:4 push5.c:5 push5:5
push5.s:5 push5.adr:5 load.both:2 load.s.both:2 const:2 const.s:2""".split()
OPS = [(o.split(":")[0], int(o.split(":")[1])) for o in OPS]

# One-line C++ per opcode. {0} is the operand. M(a) is the cell at data address a.
CODE = {
    "load.pri": "pri=M({0});", "load.alt": "alt=M({0});",
    "load.s.pri": "pri=M(frm+{0});", "load.s.alt": "alt=M(frm+{0});",
    "lref.pri": "pri=M(M({0}));", "lref.alt": "alt=M(M({0}));",
    "lref.s.pri": "pri=M(M(frm+{0}));", "lref.s.alt": "alt=M(M(frm+{0}));",
    "load.i": "CHK(pri,{at}); pri=M(pri);", "lodb.i": "CHK(pri,{at}); pri=loadb(pri,{0});",
    "const.pri": "pri={0};", "const.alt": "alt={0};",
    "addr.pri": "pri=frm+{0};", "addr.alt": "alt=frm+{0};",
    "stor.pri": "M({0})=pri;", "stor.alt": "M({0})=alt;",
    "stor.s.pri": "M(frm+{0})=pri;", "stor.s.alt": "M(frm+{0})=alt;",
    "sref.pri": "M(M({0}))=pri;", "sref.alt": "M(M({0}))=alt;",
    "sref.s.pri": "M(M(frm+{0}))=pri;", "sref.s.alt": "M(M(frm+{0}))=alt;",
    "stor.i": "CHK(alt,{at}); M(alt)=pri;", "strb.i": "CHK(alt,{at}); storeb(alt,pri,{0});",
    "lidx": "{{ucell a=alt+pri*4; CHK(a,{at}); pri=M(a);}}",
    "lidx.b": "{{ucell a=alt+(pri<<({0}&31)); CHK(a,{at}); pri=M(a);}}",
    "idxaddr": "pri=alt+pri*4;", "idxaddr.b": "pri=alt+(pri<<({0}&31));",
    "align.pri": "if({0}<4u) pri^=4u-{0};", "align.alt": "if({0}<4u) alt^=4u-{0};",
    "move.pri": "pri=alt;", "move.alt": "alt=pri;", "xchg": "{{ucell t=pri;pri=alt;alt=t;}}",
    "push.pri": "PUSH(pri);", "push.alt": "PUSH(alt);", "push.c": "PUSH({0});",
    "push": "PUSH(M({0}));", "push.s": "PUSH(M(frm+{0}));", "push.adr": "PUSH(frm+{0});",
    "pop.pri": "POP(pri);", "pop.alt": "POP(alt);",
    "heap": "alt=HEA; HEA+={0}; STKCHK({at});",
    "shl": "pri<<=(alt&31);", "shr": "pri>>=(alt&31);", "sshr": "pri=(ucell)((cell)pri>>(alt&31));",
    "shl.c.pri": "pri<<=({0}&31);", "shl.c.alt": "alt<<=({0}&31);",
    "shr.c.pri": "pri>>=({0}&31);", "shr.c.alt": "alt>>=({0}&31);",
    "smul": "pri*=alt;", "umul": "pri*=alt;", "smul.c": "pri*={0};",
    "sdiv": "sdiv(pri,alt,pri,alt,{at},frm,true);", "sdiv.alt": "sdiv(alt,pri,pri,alt,{at},frm,false);",
    "udiv": "udiv(pri,alt,pri,alt,{at},frm);", "udiv.alt": "udiv(alt,pri,pri,alt,{at},frm);",
    "add": "pri+=alt;", "sub": "pri=pri-alt;", "sub.alt": "pri=alt-pri;",
    "and": "pri&=alt;", "or": "pri|=alt;", "xor": "pri^=alt;",
    "not": "pri=!pri;", "neg": "pri=0u-pri;", "invert": "pri=~pri;", "add.c": "pri+={0};",
    "zero.pri": "pri=0;", "zero.alt": "alt=0;", "zero": "M({0})=0;", "zero.s": "M(frm+{0})=0;",
    "sign.pri": "if((pri&0xff)>=0x80) pri|=0xffffff00u;",
    "sign.alt": "if((alt&0xff)>=0x80) alt|=0xffffff00u;",
    "eq.c.pri": "pri=(pri=={0});", "eq.c.alt": "pri=(alt=={0});",
    "inc.pri": "pri++;", "inc.alt": "alt++;", "inc": "M({0})++;", "inc.s": "M(frm+{0})++;",
    "inc.i": "M(pri)++;", "dec.pri": "pri--;", "dec.alt": "alt--;", "dec": "M({0})--;",
    "dec.s": "M(frm+{0})--;", "dec.i": "M(pri)--;",
    "movs": "movs(alt,pri,{0},stk,{at},frm);", "cmps": "pri=cmps(alt,pri,{0},stk,{at},frm);", "fill": "fill(alt,pri,{0},stk,{at},frm);",
    "halt": "fail({0},{at},frm);", "bounds": "BOUNDS({0},{at});",
    "swap.pri": "{{ucell t=M(stk);M(stk)=pri;pri=t;}}", "swap.alt": "{{ucell t=M(stk);M(stk)=alt;alt=t;}}",
    "nop": "", "break": "", "push.r": "for(ucell i=0;i<{0};i++) PUSH(pri);",
    "load.both": "pri=M({0}); alt=M({1});", "load.s.both": "pri=M(frm+{0}); alt=M(frm+{1});",
    "const": "M({0})={1};", "const.s": "M(frm+{0})={1};",
}
for i in range(2, 6):  # -O2 shorthands, first operand is pushed first
    for kind in (".c", "", ".s", ".adr"):
        CODE[f"push{i}{kind}"] = " ".join(CODE["push" + kind].replace("{0}", "{%d}" % k) for k in range(i))
CMP = {"eq": "pri==alt", "neq": "pri!=alt", "less": "pri<alt", "leq": "pri<=alt", "grtr": "pri>alt",
       "geq": "pri>=alt", "sless": "(cell)pri<(cell)alt", "sleq": "(cell)pri<=(cell)alt",
       "sgrtr": "(cell)pri>(cell)alt", "sgeq": "(cell)pri>=(cell)alt"}
COND = {"jzer": "pri==0", "jnz": "pri!=0"}
for k, v in CMP.items():
    CODE[k] = f"pri=({v});"
    COND["j" + k] = v
# Natives simple enough to emit as plain C++ (args start at stk+4), unless --slow-maths says to call them all.
FLOAT_INLINE = {
    "floatadd": "pri=f2c(fadd(c2f(M(stk+4)),c2f(M(stk+8))));",
    "floatsub": "pri=f2c(c2f(M(stk+4))-c2f(M(stk+8)));",
    "floatmul": "pri=f2c(fmul(c2f(M(stk+4)),c2f(M(stk+8))));",
    "floatdiv": "pri=f2c(c2f(M(stk+4))/c2f(M(stk+8)));",
    "float": "pri=f2c((float)(cell)M(stk+4));",
    "floatcmp": "pri=fcmp(c2f(M(stk+4)),c2f(M(stk+8)));",
}
# More maths, with the exact results of open.mp's own (amxfloat.c, amxcore.c, Scripting/Core/Natives.cpp).
FAST_MATHS = {
    "floatsqroot": "pri=fsqroot(M(stk+4));",
    "floatabs": "pri=fabsolute(M(stk+4));",
    "floatround": "pri=fround(M(stk+4),M(stk+8));",
    **{f"float{f}": f"pri=f2c(lib_{f}(radians(M(stk+4),M(stk+8))));" for f in ("sin", "cos", "tan")},
    **{f: f"pri=degrees(lib_{f}(c2f(M(stk+4))));" for f in ("asin", "acos", "atan")},
    "atan2": "pri=degrees(lib_atan2(c2f(M(stk+4)),c2f(M(stk+8))));",
    "floatfract": "pri=ffract(M(stk+4));",
    "floatpower": "pri=f2c(lib_pow(c2f(M(stk+4)),c2f(M(stk+8))));",
    # no logarithm: a script error, the native reports it
    "floatlog": "if(c2f(M(stk+4))<=0||c2f(M(stk+8))<=0) {call} else pri=flog(c2f(M(stk+4)),c2f(M(stk+8)));",
    "min": "pri=(cell)M(stk+4)<=(cell)M(stk+8)?M(stk+4):M(stk+8);",
    "max": "pri=(cell)M(stk+4)>=(cell)M(stk+8)?M(stk+4):M(stk+8);",
    # a minimum above the maximum is a script error, the native reports it
    "clamp": "if((cell)M(stk+8)>(cell)M(stk+12)) {call} else pri=clamp(M(stk+4),M(stk+8),M(stk+12));",
}
# Text, unless --slow-strings says to call these too. Packed strings and wrong addresses are left to the native.
FAST_STRINGS = {
    "strlen": "if(is_text(M(stk+4),stk)) pri=text_length(M(stk+4)); else {call}",
    "strcmp": "{ucell r=text_compare(M(stk+4),M(stk+8),M(stk+12),(cell)M(stk+16),stk); if(r==NO_ANSWER) {call} else pri=r;}",
    "strfind": "{ucell r=text_find(M(stk+4),M(stk+8),M(stk+12),(cell)M(stk+16),stk); if(r==NO_ANSWER) {call} else pri=r;}",
}


# Natives that pause the script and resume it later through the interpreter: those that call amx_Sleep in PawnPlus.
# Functions that can reach one keep running as bytecode. One that is missing here is reported when it pauses.
YIELDS = re.compile(r"^(task_(wait|detach|detach_bound)|wait_(ms|ticks)|thread_(attach|detach|fix|sync)|debug_symbol_call(_list)?|"
                    r"amx_(alloc|commit|fork|fork_end|free|parallel_begin|parallel_end|tailcall))$")
# Of those, the ones that only wait, change the thread or fork. A function that calls one runs compiled until it pauses, the rest of it as Pawn.
WAITS = re.compile(r"^(task_(wait|detach|detach_bound)|wait_(ms|ticks)|thread_(attach|detach|fix|sync)|amx_(commit|fork|fork_end))$")
OTHER_PAUSES = set()  # natives of other plugins that wait, from --pauses


def read_pauses(argv):
    OTHER_PAUSES.update(n for o in argv if o.startswith("--pauses=") for n in o[9:].split(",") if n)


def yields(native):
    return native in OTHER_PAUSES or YIELDS.match(native)


def waits(native):
    return native in OTHER_PAUSES or WAITS.match(native)


# g++ -O2 is very slow on thousands of checks in a row (44 s for 7600). A function without loops that has this many goes
# in a file of its own, compiled with less optimisation: each of its instructions runs once per call at most.
MANY_CHECKS = 2000


class Amx:
    def __init__(self, path):
        b = open(path, "rb").read()
        (size, magic, fver, _, flags, defsize, cod, dat, hea, stp, cip, pubs, nats, libs, _, _, _
         ) = struct.unpack_from("<iHbbhh11i", b)
        if magic != 0xF1E0 or fver not in (8, 9):
            sys.exit(f"unsupported file: magic {magic:x} version {fver}")
        body = expand(b[cod:size], (hea - cod) // 4) if flags & 4 else \
            list(struct.unpack_from(f"<{(hea - cod) // 4}I", b, cod))
        self.code, self.data = body[:(dat - cod) // 4], body[(dat - cod) // 4:]
        self.cod, self.dat = cod, dat
        self.heap_start, self.stack_top, self.main = hea - dat, stp - dat - 4, cip  # like amx_Init

        def table(start, end):
            out = []
            for p in range(start, end, defsize):
                addr, name = struct.unpack_from("<Ii", b, p)
                out.append((b[name:b.index(b"\0", name)].decode("latin-1"), addr))
            return out
        self.publics, self.natives = table(pubs, nats), table(nats, libs)


def expand(raw, count):
    """Undo compact encoding: 7 bits per byte, most significant first, bit 6 of the first is the sign."""
    out = []
    for m in re.finditer(rb"\0+|[\x80-\xff]*[\0-\x7f]", raw):  # a run of zeros, or one number
        if raw[m.start()] == 0:
            out += [0] * len(m[0])
            continue
        v = -1 if m[0][0] & 0x40 else 0
        for c in m[0]:
            v = (v << 7) | (c & 0x7F)
        out.append(v & 0xFFFFFFFF)
    if len(out) != count:
        sys.exit(f"compact decode gave {len(out)} cells, expected {count}")
    return out


def data_hash(data):
    """FNV-1a per cell. Data is mostly zeros, and a run of those is one multiplication."""
    h = 2166136261
    for m in re.finditer(rb"\0+|[^\0]+", bytes(map(bool, data))):
        if m[0][0]:
            for v in data[m.start():m.end()]:
                h = ((h ^ v) * 16777619) & 0xFFFFFFFF
        else:
            h = h * pow(16777619, len(m[0]), 1 << 32) & 0xFFFFFFFF
    return h


def decode(code):
    pos = 0
    while pos < len(code):
        op = code[pos]
        if op >= len(OPS):
            sys.exit(f"unknown opcode {op} at {pos * 4:#x} ")
        name, n = OPS[op]
        if name == "casetbl":
            n = 2 + 2 * code[pos + 1]
        yield pos * 4, name, code[pos + 1:pos + 1 + n]
        pos += 1 + n


def blocker(amx, name, args):
    """Why this instruction keeps its function in the interpreter, or None."""
    if name in ("sysreq.c", "sysreq.n"):
        nat = amx.natives[args[0]][0]
        return nat if yields(nat) and not waits(nat) else None
    if name == "halt" and args[0] == 0:
        return "stops the script without an error"
    if name == "lctrl" and args[0] in (254, 255):
        return "asks for crashdetect"  # only the interpreter can answer, or pawn2native-crashdetect in its place
    if name in ("lctrl", "sctrl") and args[0] == 6 or name in (
            "none", "ret", "call.pri", "jrel", "sysreq.pri", "jump.pri", "file", "line", "symbol", "srange", "symtag"):
        return " ".join([name] + [str(v) for v in args])
    # reading or changing the caller's saved frame or return address
    if (".s" in name or name in ("addr.pri", "addr.alt", "push.adr")) and name not in ("sign.pri", "sign.alt") \
            and any(v in (0, 4) for v in (args[:1] if name == "const.s" else args)):
        return f"{name} {args[0]} (caller's frame)"
    return None


# Functions whose own bytecode is rewritten while the script runs: amx_assembly fills in this one's switch table.
REWRITTEN = {"UnsafeUnrelocateOpcode"}


def address_calls(body, tables):
    """Calls of a function by its address, which hand-written code makes itself: it pushes the address to return to, and
    then jumps ("lctrl 6; add.c N; push.pri; const.pri function; sctrl 6"). As {address of the sctrl: (function, or None if
    only known when it runs, return address, address of the lctrl)}. Other uses of these two instructions are not in here."""
    code = [i for i in body if i[1] not in ("break", "nop")]
    here = {a for a, _, _ in body[1:]}
    jumps = {t for _, name, args in body for t in (args[:1] if name == "jump" or name in COND else tables[args[0]][1::2] if name == "switch" else [])}
    out = {}
    for i, (at, name, args) in enumerate(code):
        if name != "lctrl" or args[0] != 6:
            continue
        rest = code[i + 1:i + 6]
        if len(rest) > 1 and rest[1][1:] == ("lctrl", [8]):  # asks a JIT for the address instead, the interpreter ignores it
            del rest[1]
        if [n for _, n, _ in rest[:2]] != ["add.c", "push.pri"] or len(rest) < 4 or rest[3][1:] != ("sctrl", [6]):
            continue
        _, load, function = rest[2]
        end = rest[3][0]
        back = (at + 8 + rest[0][2][0]) % (1 << 32)
        if load not in ("const.pri", "load.pri", "load.s.pri", "lref.pri", "lref.s.pri") or back not in here or any(at < t <= end for t in jumps):
            continue
        out[end] = function[0] if load == "const.pri" else None, back, at
    return out


def rewrites_itself(amx):
    """YSI rewrites parts of the script while it starts (hooks, inline functions, ...). Then compiled code only takes over
    after that, and functions that were changed stay in Pawn. "@CO_" callbacks are the ones that do it. sscanf has one too, but doesn't rewrite anything."""
    return any(name.startswith("@CO_") and name != "@CO_SSCANF" for name, _ in amx.publics)


def uses_return_address(body):
    """Can read or change its return address, such as addressof in amx_assembly: the caller has to be real bytecode."""
    return any(4 in args and ".s" in name and name != "const.s" or name == "const.s" and args[0] == 4
               or name in ("addr.pri", "addr.alt", "push.adr") and args[0] in (0, 4) for _, name, args in body)


def skips_caller(body):
    """Restores its caller's frame itself, so its "retn" returns from the caller too (y_remote in YSI)."""
    return any(name == "sctrl" and args[0] == 5 for _, name, args in body) and \
        any(name in ("load.s.pri", "load.s.alt") and args[0] == 0 for _, name, args in body)


def always_fails(body):
    """Only stops the script. Such functions are placeholders: a library replaces the calls to them at startup by
    rewriting the bytecode, like ___ in pp_va, so the code that calls them must stay bytecode."""
    for _, name, args in body:
        if name == "halt":
            return args[0] not in (0, 12)
        if name in ("retn", "jump", "switch") or name in COND:
            return False
    return False


def takes_register(body):
    """Hand-written functions can use a value that their caller left in a register. A compiled call doesn't pass those on."""
    known = set()
    for _, name, args in body[1:]:
        code = {**CODE, **COND, "stack": "alt=stk;", "lctrl": "pri=0;", "sctrl": "HEA=pri;", "switch": "HEA=pri;"}.get(name)
        if code is None:  # a call, a native or the end
            return False
        code = re.sub(r"POP\((\w+)\)", r"\1=0", code)
        for reg in ("pri", "alt"):
            if reg not in known and re.search(rf"\b{reg}\b(?!=[^=])", code):
                return True
        known |= {reg for reg in ("pri", "alt") if re.search(rf"\b{reg}=[^=]", code)}
        if name in COND or name in ("jump", "switch", "halt") or known == {"pri", "alt"}:
            return False
    return False


def reads_alt(body, tables, i):
    """Whether the code from this instruction on uses what alt held before. After a pause it isn't there any more."""
    index = {a: n for n, (a, _, _) in enumerate(body)}
    todo, seen = [i], set()
    while todo:
        i = todo.pop()
        if i in seen or i >= len(body):
            continue
        seen.add(i)
        _, name, args = body[i]
        if name in ("call", "retn", "halt", "stack", "casetbl"):  # a called function doesn't look at it, "stack" sets it
            continue
        if name == "switch":
            todo += [index[t] for t in tables[args[0]][1::2] if t in index]
            continue
        if name == "jump" or name in COND:
            if "alt" in COND.get(name, ""):
                return True
            todo += [index[args[0]]] * (args[0] in index) + [i + 1] * (name != "jump")
            continue
        code = re.sub(r"POP\((\w+)\)", r"\1=0", CODE.get(name, ""))
        if re.search(r"\balt\b(?!=[^=])", code):
            return True
        if not re.search(r"\balt=[^=]", code):
            todo.append(i + 1)
    return False


def resumes(amx, body, tables, end, reach=None):
    """Whether this function can continue in Pawn after a pause. Its first instructions, up to "end", are gone. With
    "reach", only look at the places where a pause is expected."""
    if any(body[0][0] < t < end for _, name, args in body
           for t in (args[:1] if name == "jump" or name in COND else tables[args[0]][1::2] if name == "switch" else [])):
        return False
    by_address = address_calls(body, tables)
    for i, (a, name, args) in enumerate(body):
        if a in by_address:
            to, back, _ = by_address[a]
            if back < end and (not reach or to is None or to in reach):
                return False
            continue
        if name in ("sysreq.c", "sysreq.n"):
            stops = not reach or yields(amx.natives[args[0]][0])
        elif name == "call":
            stops = not reach or args[0] in reach
        else:
            stops = name == "halt" and args[0] == 12
        # A "sleep" is run by the interpreter itself, so it has to be there too.
        if stops and ((a if name == "halt" else a + 4 + 4 * len(args)) < end or name != "call" and reads_alt(body, tables, i + 1)):
            return False
    return True


def resume_points(amx, body, tables, reach):
    """Where compiled code can go on after a pause: behind each instruction that is expected to pause, or that called a function
    which did. Not after "sysreq.n" (-O2): the interpreter leaves a wrong stack
    pointer behind when that pauses, so such a script crashes as Pawn too."""
    return sorted({a + 8 for a, name, args in body if name == "sysreq.c" and yields(amx.natives[args[0]][0]) or
                   name == "call" and args[0] in reach or name == "halt" and args[0] == 12} |
                  {back for to, back, _ in address_calls(body, tables).values() if to in reach})


def changes_arguments(body):
    """Changes how many arguments it takes off the stack when it returns. A compiled call doesn't look at that."""
    return any(args[:1] == [8] and name in ("stor.s.pri", "stor.s.alt", "inc.s", "dec.s", "zero.s", "const.s") for _, name, args in body)


def cases_found(table, windows):
    """The interpreter looks for a case with a binary search that subtracts. On Linux that goes wrong when values are more
    than 2^31 apart, and such a case never matches. The Windows server is built by another compiler, which compares the
    values instead, so it finds them all. Keep the ones the server finds, as (value, address)."""
    values = [v - (1 << 32) if v >> 31 else v for v in table[2::2]]
    for i, value in enumerate(values):
        low, high = 0, len(values) - 1
        while low <= high:
            mid = (low + high) // 2
            diff = values[mid] - value
            if not windows:
                diff = (diff + (1 << 31)) % (1 << 32) - (1 << 31)
            if diff == 0:
                if mid == i:
                    yield table[2 + i * 2], table[3 + i * 2]
                break
            low, high = (mid + 1, high) if diff < 0 else (low, mid - 1)


def hooked_functions(amx, funcs):
    """The targets of `hook function` in pp_hooks, which points the calls to them somewhere else at startup. The generated
    public (@Fd_, or @Fe_ and @Fl_ for early and late hooks) contains the function's address."""
    named = {at for name, at in amx.publics if name.startswith(("@Fd_", "@Fe_", "@Fl_"))}
    return {args[0] for f, body in funcs if f in named for _, name, args in body if name in ("const.pri", "push.c") and args[0] != f}


def moves_heap(body):
    """Sets the heap or stack pointer itself. Pawn code calling it must run the original, to see the change."""
    return any(name == "sctrl" and args[0] in (2, 4, 5) for _, name, args in body)


def redirect_size(ins):
    """Bytes for "proc; sysreq MAGIC; retn"."""
    return 16 if any(name == "sysreq.c" for _, name, _ in ins) else 20


def boundary(body, end, at):
    """The first instruction at or after this address, so code that scans the script stays in step."""
    return next((a for a, _, _ in body if a >= at), end)


FAILS = re.compile(r"bounds|.*\.i$|strb|lodb|lidx|[su]div|halt|stack|heap|movs|cmps|fill|call|sysreq")


def stub_place(ins, funcs, size, reason, need=4, after=0):
    """Room for a few instructions, this much more than a redirect, in the unused part of a redirected function after
    this address: (address, end)."""
    room = redirect_size(ins)
    fallback = None
    for f, body in funcs:
        if f in reason or moves_heap(body):
            continue
        start = boundary(body, f + size[f], f + room)
        for i, (at, _, _) in enumerate(body):
            end = at + room + need
            if at < max(start, after) or end > f + size[f]:
                continue
            place = at, boundary(body, f + size[f], end)
            fallback = fallback or place
            # An error in the original code at this place could not be shown exactly, so prefer one without any.
            if at > start and not any(a < end and FAILS.match(name) for a, name, _ in body[i - 1:]):
                return place
    return fallback


def on_thread(amx, funcs, tables, stubs):
    """The functions that can be called between thread_detach and thread_attach. There PawnPlus replaces the callback of the
    script, which a redirect to compiled code needs, so these keep their original code. Compiled code calls the compiled ones."""
    def uses(native):
        return {f for f, body in funcs if any(name in ("sysreq.c", "sysreq.n") and amx.natives[args[0]][0] == native for _, name, args in body)}
    called = uses("thread_fix")  # by code on a thread, that one is for a callback that is called there
    leaves = set()  # can return without thread_attach
    before = None
    index = {f: {a: i for i, (a, _, _) in enumerate(body)} for f, body in funcs}
    by_address = {at: call for _, body in funcs for at, call in address_calls(body, tables).items()}
    detaches = uses("thread_detach")
    while (detaches or called) and before != (len(called), len(leaves)):
        before = len(called), len(leaves)
        for f in called & set(stubs):
            called.update(stubs[f][1][1::2])
        for f, body in funcs:
            if f not in called and f not in detaches and not any(
                    name == "call" and args[0] in leaves or a in by_address and by_address[a][0] in leaves for a, name, args in body):
                continue
            todo, seen = [(0, f in called)], set()
            while todo:
                state = i, thread = todo.pop()
                if state in seen or i >= len(body):
                    continue
                seen.add(state)
                at, name, args = body[i]
                if at in by_address:
                    name, args = "call", by_address[at][:1]
                if name in ("sysreq.c", "sysreq.n"):
                    native = amx.natives[args[0]][0]
                    thread = native == "thread_detach" or thread and native not in ("thread_attach", "thread_fix")
                elif name == "call":
                    if thread:
                        called.add(args[0])
                    thread |= args[0] in leaves
                elif name == "retn":
                    if thread and f not in called:
                        leaves.add(f)
                    continue
                to = tables[args[0]][1::2] if name == "switch" else args[:1] if name == "jump" or name in COND else []
                todo += [(index[f][t], thread) for t in to if t in index[f]]
                if at in by_address:
                    todo.append((index[f][by_address[at][1]], thread))
                elif name not in ("jump", "switch", "halt"):
                    todo.append((i + 1, thread))
    return called & ({f for f, _ in funcs} | set(stubs))


def unknown_calls(amx, funcs, calls, reach):
    """Why a call to an address that is only known when it runs has to stay in Pawn, or None. It could be any function whose
    address the script has somewhere, so none of those may do what a compiled caller can't handle."""
    if any(name in ("thread_detach", "thread_fix") for name, _ in amx.natives):
        return "calls an address, maybe on a PawnPlus thread"
    if reach and any(uses_return_address(body) for _, body in funcs):
        return "calls an address, and libraries can find that of a function that pauses"  # addressof in amx_assembly
    odd = set(reach)
    for f, body in funcs:
        if uses_return_address(body) or skips_caller(body) or takes_register(body) or changes_arguments(body):
            odd.add(f)
    ends = {f for f, body in funcs if any(name == "halt" and args[0] == 0 for _, name, args in body)}
    grew = True
    while grew:
        more = {f for f, cs in calls.items() if f not in ends and cs & ends}
        ends |= more
        grew = bool(more)
    odd |= ends
    known = {at for _, at in amx.publics} | {v for _, body in funcs for _, name, args in body
                                             if name.startswith(("const", "push")) and not name.endswith((".s", ".adr")) for v in args}
    if odd & known:  # a script's data can't start with the address of a function, there is no way to write that
        return "calls an address, which can be a function that pauses or uses its caller"
    return None


def analyse(amx):
    """Split the script into functions and decide which have to stay interpreted."""
    ins = list(decode(amx.code))
    tables = {a: args for a, name, args in ins if name == "casetbl"}
    funcs = []
    for i in ins:
        if i[1] == "proc":
            funcs.append((i[0], []))
        if funcs:
            funcs[-1][1].append(i)
    starts = {f[0] for f in funcs}
    # State functions: "load.pri var; switch" stubs before the first function pick the real one.
    stubs = {}
    for i, (addr, name, args) in enumerate(ins[:-1]):
        if name == "proc":
            break
        if name == "load.pri" and ins[i + 1][1] == "switch":
            stubs[addr] = (args[0], tables[ins[i + 1][2][0]])
    # States without a version of the function lead to a "halt 13" (invalid state) at the start of the script.
    invalid = {a for a, name, args in ins[:next((i for i, v in enumerate(ins) if v[1] == "proc"), 0)]
               if name == "halt" and args[0] == 13}
    starts |= invalid & {t for _, table in stubs.values() for t in table[1::2]}
    calls, reason = {}, {}
    for a, (_, t) in stubs.items():
        if set(t[1::2]) - starts:
            sys.exit(f"state stub {a:#x} jumps to a non-function")
        calls[a] = set(t[1::2])
    starts |= set(stubs)
    order = sorted(starts) + [len(amx.code) * 4]
    size = {a: b - a for a, b in zip(order, order[1:])}
    rewritten = {a for n, a in amx.publics if n in REWRITTEN}
    anywhere = set()  # functions that call an address which is only known when they run
    for start, body in funcs:
        by_address = address_calls(body, tables)
        calls[start] = {args[0] for _, name, args in body if name == "call"} | {to for to, _, _ in by_address.values() if to is not None}
        if any(to is None for to, _, _ in by_address.values()):
            anywhere.add(start)
        fine = by_address.keys() | {at for _, _, at in by_address.values()}
        why = next(filter(None, (blocker(amx, name, args) for a, name, args in body if a not in fine)), None)
        if start in rewritten:
            why = "rewritten at startup"
        if why is None and takes_register(body):
            why = "takes a value in a register"
        if why is None and changes_arguments(body):
            why = "changes its number of arguments"
        if why is None and calls[start] - starts:
            why = "call into the middle of a function"
        if why:
            reason[start] = why
    # Hand-written code can run on into the next function with a result in a register (SetTimerExAddr in YSI).
    # Entering a function from there is no call, so both stay as they are.
    for (start, body), (after, _) in zip(funcs, funcs[1:]):
        if next(name for _, name, _ in reversed(body) if name != "casetbl") not in ("retn", "jump", "switch", "halt"):
            reason.setdefault(start, "runs on into the next function")
            reason.setdefault(after, f"reached from the end of {start:#x}")
    # Compiled code can call into bytecode, except where the call can't come back in one go.
    direct = {f: "return address used by" for f, body in funcs if uses_return_address(body)}
    direct |= {f: "caller skipped by" for f, body in funcs if skips_caller(body)}
    direct |= {f: "register read by" for f, body in funcs if takes_register(body)}
    direct |= {f: "arguments changed by" for f, body in funcs if changes_arguments(body)}
    direct |= {f: "placeholder" for f, body in funcs if always_fails(body)}
    hooked = hooked_functions(amx, funcs)
    direct |= {f: "hooked function" for f, _ in funcs if f in hooked}
    for f, cs in calls.items():
        hit = next((c for c in cs if c in direct), None)
        if f not in reason and hit is not None:
            reason[f] = f"{direct[hit]} {hit:#x}"
    # Functions that can be on the stack when the script pauses. Each has to be able to continue in Pawn.
    reach = {f for f, body in funcs if any(name in ("sysreq.c", "sysreq.n") and yields(amx.natives[args[0]][0]) or
                                           name == "halt" and args[0] == 12 for _, name, args in body)}
    grew = True
    while grew:
        more = {f for f, cs in calls.items() if f not in reach and cs & reach}
        reach |= more
        grew = bool(more)
    threads = on_thread(amx, funcs, tables, stubs)
    if anywhere - reason.keys():
        why = unknown_calls(amx, funcs, calls, reach | threads)
        if why:
            reason.update({f: why for f in anywhere if f not in reason})
    room = redirect_size(ins)
    for f, body in funcs:
        if f in reach and f not in reason and size[f] >= room and \
                not resumes(amx, body, tables, boundary(body, f + size[f], f + room), reach):
            reason[f] = "can't continue after a pause"
    # A pause can't go through compiled code that waits for a function in Pawn, so the callers of those stay too.
    pausing = {f for f in reason if f in reach} | {f for f, body in funcs if any(name == "halt" and args[0] == 0 for _, name, args in body)}
    back = stub_place(ins, funcs, size, reason.keys() | reach | threads)
    if not back:
        pausing |= set(reason)
    if not back or not stub_place(ins, funcs, size, reason.keys() | reach | threads, -4, back[1]):
        for f, body in funcs:
            if any(name == "halt" and args[0] == 12 for _, name, args in body):
                reason.setdefault(f, "sleep")
                pausing.add(f)
    grew = True
    while grew:  # the callers of functions that pause stay too
        grew = False
        for f, cs in calls.items():
            hit = next((c for c in cs if c in pausing), None)
            if f not in pausing and hit is not None:
                pausing.add(f)
                reason.setdefault(f, f"calls {hit:#x}")
                grew = True
    return ins, funcs, tables, stubs, starts, size, calls, reason, reach, threads


def main():
    src, dst = sys.argv[1:3]
    # Two older options: --no-inline-floats alone is the same as --slow-maths, with --fast-maths it only calls FLOAT_INLINE.
    slow, no_floats = "--slow-maths" in sys.argv, "--no-inline-floats" in sys.argv
    fast = {} if slow or no_floats and "--fast-maths" not in sys.argv else FAST_MATHS
    if "--slow-strings" not in sys.argv:
        fast = {**fast, **FAST_STRINGS}
    inline = {**({} if slow or no_floats else FLOAT_INLINE), **fast}
    windows = "--windows" in sys.argv
    plugin = "--plugin" in sys.argv  # leaves out the script's data, which only tests/host.cpp needs
    amx = Amx(src)
    read_pauses(sys.argv)
    unused = OTHER_PAUSES - {n for n, _ in amx.natives}
    if unused:
        print(f"--pauses: the script doesn't call {', '.join(sorted(unused))}")
    ins, funcs, tables, stubs, starts, size, calls, reason, reach, threads = analyse(amx)
    out = ['#include "runtime.h"']
    w = out.append
    h = data_hash(amx.data)
    first = {}
    for addr, name, _ in ins:
        first.setdefault(name, addr)
    w("#ifdef PLUGIN\n#define DATA nullptr\n#else")
    if not plugin:
        w("static const ucell DATA[] = {" + ",".join(f"{v}u" for v in amx.data) + "};")
    w("NativeDef NATIVES[] = {" + "".join(f'{{"{n}",0}},' for n, _ in amx.natives) + "{0,0}};\n#endif")
    back = stub_place(ins, funcs, size, reason.keys() | reach | threads) or (0, 0)
    failed = stub_place(ins, funcs, size, reason.keys() | reach | threads, -4, back[1]) or (0, 0)
    w(f"const Image IMG = {{DATA, {len(amx.data) * 4}u, {amx.heap_start}u, {amx.stack_top}u, "
      f"{len(amx.code) * 4}u, {h}u, {first.get('proc', 0)}u, {first.get('sysreq.c', first.get('sysreq.n', 0))}u, "
      f"{first.get('retn', 0)}u, {0 if 'sysreq.c' in first else 1}u, "
      f"{back[0]}u, {back[1]}u, {failed[0]}u, {failed[1]}u}};")
    if not {"sysreq.c", "sysreq.n"} & set(first):
        sys.exit("this script calls no natives, nothing to compile")
    for a in sorted(starts):
        w(f"Regs f{a:x}(ucell stk);")

    late = rewrites_itself(amx)
    number = {a: i for i, a in enumerate(sorted(starts))}

    def guard(a):
        return f"if(__builtin_expect(CHANGED[{number[a]}],0)) return interpret({a}u,stk); " if late else ""
    w(f"extern const bool LATE = {int(late)};\nunsigned char CHANGED[{len(starts)}], HELD[{len(starts)}];")
    edges = [] if late else [(number[c], number[f]) for f, cs in sorted(calls.items()) if f not in reason
                             for c in sorted(cs) if c not in reason]
    w("const CallDef CALLS[] = {" + "".join(f"{{{c},{f}}}," for c, f in edges) + f"{{0,0}}}};\nconst int CALL_COUNT = {len(edges)};")
    for a in sorted(starts - set(stubs) - {f for f, _ in funcs}):
        w(f"Regs f{a:x}(ucell stk) {{ fail(13u,{a}u,M(stk-4)); }}")
    for a, (var, t) in stubs.items():
        cases = "".join(f"case {v}u: return f{to:x}(stk);" for v, to in cases_found(t, windows))
        w(f"Regs f{a:x}(ucell stk) {{ {guard(a)}switch(M({var}u)) {{ {cases} default: return f{t[1]:x}(stk); }} }}")
    # Large scripts: spread functions over several files (out.1.cpp, ...) by size, to compile in parallel.
    parts = max(1, len(ins) // 25000)
    decls = ['#include "runtime.h"'] + [f"Regs f{a:x}(ucell stk);" for a in sorted(starts)]
    room = redirect_size(ins)
    bins = [[0, i, []] for i in range(parts)] if parts > 1 else []
    long = []  # goes to out.long.cpp
    points_of = {}  # where compiled code can go on after a pause: the function
    head = out
    for start, body in sorted(funcs, key=lambda f: -len(f[1])) if bins else funcs:
        if start in reason:
            w(f"Regs f{start:x}(ucell stk) {{ return interpret({start}u, stk); }}")
            continue
        here = {a for a, _, _ in body}
        by_address = address_calls(body, tables)
        own_address = {at for _, _, at in by_address.values()}
        targets, loops = set(), False
        for a, name, args in body:
            to = args[:1] if name == "jump" or name in COND else tables[args[0]][1::2] if name == "switch" else \
                [by_address[a][1]] if a in by_address else []
            targets.update(to)
            loops |= any(t <= a for t in to)
        # Taking more off the stack than was put on it only happens in hand-written code.
        locals_size = sum(-args[0] % (1 << 32) if args[0] >> 31 else 0 for _, name, args in body if name == "stack") + \
            4 * sum(len(args) if re.match(r"push\d", name) else 1 for _, name, args in body if name.startswith("push"))
        # When every path returns, pawncc leaves an unreachable jump to the end of the function.
        dead = {t for t in targets - here if t == start + size[start]}
        if targets - here - dead:
            sys.exit(f"jump out of function {start:#x}")
        text = []
        w = text.append
        # A function that can pause gets a second version, which starts behind the pauses. The first one stays as fast as it was.
        resumed = resume_points(amx, body, tables, reach) if start in reach else []
        points_of.update({t: start for t in resumed})
        for points in [[], resumed] if resumed else [[]]:
            if points:
                w(f"Regs f{start:x}(ucell at, ucell frm, ucell stk, ucell pri, ucell alt) {{ switch(at) {{ " +
                  " ".join(f"case {t}u: goto R{t:x};" for t in points) + " default: __builtin_unreachable(); }")
            else:
                w(f"Regs f{start:x}(ucell stk) {{ {guard(start)}ucell pri=0, alt=0, frm; stk-=4; frm=stk; STKCHK({boundary(body, start, start + room)}u);")
            prev = None
            behind = {back for to, back, _ in by_address.values() if to in reach} & set(points)
            for a, name, args in body:
                if a in targets:
                    w(f"L{a:x}:;")
                    prev = None
                if a in behind:
                    w(f"R{a:x}:;")
                x = f"{args[0]}u" if args else ""
                if name in ("proc", "casetbl"):
                    pass
                elif a in own_address:
                    w(f"pri={a + 8}u;")
                elif a in by_address:  # the return address is on the stack already
                    to, back, _ = by_address[a]
                    w(f"M(stk-4)=frm; {{ucell n=M(stk+4); Regs r={'call_address(pri,stk)' if to is None else f'f{to:x}(stk)'}; pri=r.pri; alt=r.alt; stk+=8+n;}} goto L{back:x};")
                elif name == "call":
                    if args[0] not in starts:
                        sys.exit(f"call to non-function {args[0]:#x}")
                    # the argument byte count is normally pushed right before the call
                    cnt = f"{prev[1][0]}u" if prev and prev[0] == "push.c" else "M(stk+4)"
                    w(f"PUSH({a + 8}u); M(stk-4)=frm; {{ucell n={cnt}; Regs r=f{args[0]:x}(stk); pri=r.pri; alt=r.alt; stk+=8+n;}}")
                elif name == "sysreq.c":
                    nat = amx.natives[args[0]][0]
                    w(inline.get(nat, "{call}").replace("{call}", f"pri=sysreq({args[0]},stk,frm,{a}u,{a + 8}u);"))
                elif name == "sysreq.n":
                    nat = amx.natives[args[0]][0]
                    work = fast.get(nat, "{call}").replace("{call}", f"pri=sysreq({args[0]},stk,frm,{a}u,{a + 12}u);")
                    w(f"PUSH({args[1]}u); {work} stk+={args[1]}u+4;")
                elif name == "retn":
                    w("return {pri,alt};")
                elif name == "jump":
                    w(f"goto L{args[0]:x};")
                elif name in COND:
                    w(f"if({COND[name]}) goto L{args[0]:x};")
                elif name == "switch":
                    t = tables[args[0]]
                    cases = "".join(f"case {v}u: goto L{to:x};" for v, to in cases_found(t, windows))
                    w(f"switch(pri) {{ {cases} default: goto L{t[1]:x}; }}")
                elif name == "halt" and args[0] == 12:
                    w(f"sleep_at({a}u,frm,stk,pri);")
                elif name == "stack":
                    w(f"alt=stk; stk+={x};" + (f" STKCHK({a}u);" if args[0] >> 31 else f" STKLOW({a}u);" if args[0] > locals_size else ""))
                elif name == "heap" and args[0] >> 31:
                    w(CODE[name].format(x, at=f"{a}u") + f" HEAPLOW({a}u);")
                elif name == "lctrl":  # unknown numbers do nothing, like in the interpreter
                    w({0: f"pri={amx.cod}u;", 1: f"pri={amx.dat}u;", 2: "pri=HEA;", 3: "pri=IMG.stack_top;",
                       4: "pri=stk;", 5: "pri=frm;", 9: "pri=flags();"}.get(args[0], ""))
                elif name == "sctrl":  # 254 and 255 are crashdetect settings
                    w({2: "HEA=pri;", 4: "stk=pri;", 5: "frm=pri;"}.get(args[0], ""))
                elif name in CODE:
                    w(CODE[name].format(*[f"{v}u" for v in args], at=f"{a}u"))
                else:
                    sys.exit(f"no translation for {name}")
                if a + 8 in points and a + 8 not in behind and name in ("sysreq.c", "call", "halt"):
                    w(f"R{a + 8:x}:;")
                prev = (name, args)
            for t in dead:
                w(f"L{t:x}:;")
            w("halt(1001); }")
        w = head.append
        if plugin and not loops and sum(line.count("CHK(") for line in text) > MANY_CHECKS:
            long += text
        elif bins:
            b = min(bins)
            b[0] += len(body)
            b[2] += text
        else:
            head += text

    # Every function's entry is redirected, so interpreted code also ends up in the compiled versions.
    # Functions that stay interpreted, or are too small for the redirect, are listed without code (0).
    ends = {f: boundary(body, f + size[f], f + room) for f, body in funcs}
    names = {a: n for n, a in amx.publics}
    names.setdefault(amx.main, "main")
    pawn_only = set(reason) | threads | {f for f, body in funcs if moves_heap(body) and f not in names}
    w("const PublicDef ENTRIES[] = {" + "".join(
        f'{{"{names.get(a) or f"function {a:#x}"}",{0 if a in pawn_only or size[a] < room else f"f{a:x}"},{a}u,{int(a in names)},{ends.get(a, a + room)}u}},'
        for a in sorted(starts)) + "};")
    w(f"const int ENTRY_COUNT = {len(starts)};")
    bodies = dict(funcs)
    w("extern const unsigned char RESUMES[] = {" + ",".join(str(
        0 if a not in bodies else 2 if a in reach and a not in reason else
        int(a in pawn_only or size[a] < room or resumes(amx, bodies[a], tables, ends[a]))) for a in sorted(starts)) + "};")
    # Functions that never call one in Pawn, whatever they call. Only those can run on a thread with sync_interrupt.
    mixed = set(starts) if late else set(reason) | {f for f, body in funcs if any(to is None for to, _, _ in address_calls(body, tables).values())}
    grew = True
    while grew:
        more = {f for f, cs in calls.items() if f not in mixed and cs & mixed}
        mixed |= more
        grew = bool(more)
    w("extern const unsigned char PURE[] = {" + ",".join(str(int(a not in mixed)) for a in sorted(starts)) + "};")
    w("extern const PublicFn UNMARKED[] = {" + ",".join(
        f"f{a:x}" if a in threads and a not in reason and not moves_heap(bodies.get(a, [])) else "0" for a in sorted(starts)) + "};")
    detaches = {a + 8 for a, name, args in ins if name == "sysreq.c" and amx.natives[args[0]][0] == "thread_detach"} & set(points_of)
    # Natives go through this table on a PawnPlus thread, see on_thread in plugin.cpp.
    w(f"#ifdef PLUGIN\nNativeDef THREAD_TABLE[{len(amx.natives) if detaches else 1}];\n#endif\nextern const int THREAD_NATIVES = {len(amx.natives) if detaches else 0};")
    w("".join(f"Regs f{f:x}(ucell at, ucell frm, ucell stk, ucell pri, ucell alt);\n" for f in sorted(set(points_of.values()))) +
      "extern const PointDef POINTS[] = {" + "".join(f"{{{t}u,f{f:x},{int(t in detaches)}}}," for t, f in sorted(points_of.items())) + f"{{0,0,0}}}};\nextern const int POINT_COUNT = {len(points_of)};")
    w("const PublicDef PUBLICS[] = {" + "".join(f'{{"{n}",f{a:x},{a}u,1,0}},' for n, a in amx.publics) + "{0,0,0,0,0}};")
    w(f"const PublicFn MAIN = {'f%x' % amx.main if amx.main in starts else '0'};")
    open(dst, "w").write("\n".join(out) + "\n")
    if long:
        open(f"{dst.removesuffix('.cpp')}.long.cpp", "w").write("\n".join(decls + long) + "\n")
    for _, i, text in bins:
        open(f"{dst.removesuffix('.cpp')}.{i + 1}.cpp", "w").write("\n".join(decls + text) + "\n")
    print(f"{len(funcs)} functions, {len(ins)} instructions, code {len(amx.code) * 4} bytes, "
          f"data {len(amx.data) * 4} bytes, {len(amx.natives)} natives, {len(amx.publics)} publics")
    direct = {f"{f:#x} {names.get(f, '')}".strip(): r for f, r in reason.items() if not r.startswith("calls")}
    print(f"left interpreted: {len(reason)} functions" + (f", because of {direct}" if direct else ""))
    if threads - set(reason):
        print(f"Pawn code runs these as Pawn too, a PawnPlus thread can call them: {len(threads - set(reason))} functions")


if __name__ == "__main__":
    main()
