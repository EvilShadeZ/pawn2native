#!/usr/bin/env python3
"""Pack pawn2native, Python and g++ into one program that needs nothing installed. Linux only for now.

  python3 release/build.py out/pawn2native [--loader-file pawn2native-loader.so]

It takes this computer's own Python and g++, so compiled scripts come out the same as with pawn2native.py here. Needs
gcc, zlib1g-dev and the 32-bit libstdc++. The licences of everything packed in go along, see NOTICE below.
"""
import argparse
import concurrent.futures as cf
import gzip
import hashlib
import modulefinder
import os
import py_compile
import re
import shutil
import struct
import subprocess
import sys
import sysconfig
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
APP = HERE.parent
sys.path.insert(0, str(APP))
sys.dont_write_bytecode = True
from pawn2native import LIBS  # noqa: E402

FILE, PROGRAM, WRAPPER, END = range(4)
PART = 1 << 23
UNUSED = ["pydoc", "unittest", "doctest", "asyncio", "multiprocessing", "tkinter", "email", "http", "xml", "ctypes", "pdb", "ssl", "test",
          "urllib", "_pyrepl", "curses", "sqlite3", "importlib.metadata", "concurrent.futures.process", "distutils"]
NOTICE = """pawn2native itself is under the MIT licence. This program also contains separate programs and libraries under
their own licences, unchanged, from the packages below. The licence of each is in this folder. Several are under the
GPL or LGPL, so you have a right to their source code: every link below leads to the source of exactly that version.

"""


def run(*cmd):
    return subprocess.run([str(c) for c in cmd], check=True, stdout=subprocess.PIPE, text=True).stdout


def libraries(program):
    """The shared libraries a program needs, by the name it asks for."""
    return {Path(m[1]).name: Path(m[2]) for m in re.finditer(r"^\s*(\S+)(?: =>)? (/\S+) \(", run("ldd", program).replace(
        "\t/", "\tx => /"), re.M) if m[1] != "x"}


def packages(files):
    """(package, version, source package, source version) of the packages these files come from."""
    def owner(f):
        for name in dict.fromkeys((str(f), str(f.resolve()), str(f.resolve()).removeprefix("/usr"))):
            r = subprocess.run(["dpkg-query", "-S", name], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
            owners = [line for line in r.stdout.splitlines() if not line.startswith("diversion ")]
            if owners:
                return owners[0].split(": ")[0].split(",")[0]
        sys.exit(f"no package has {f}, so its licence is unknown")

    with cf.ThreadPoolExecutor() as pool:
        found = set(pool.map(owner, files))
    return sorted(tuple(run("dpkg-query", "-W", "-f", "${Package}\t${Version}\t${source:Package}\t${source:Version}", p).split("\t"))
                  for p in found)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("output", type=Path)
    p.add_argument("--loader-file", type=Path, help="also pack this loader, for --loader")
    a = p.parse_args()

    files = {}  # path when unpacked: (kind, contents)
    origins = []  # files from this computer's packages

    def add(path, source, kind=FILE):
        files[path] = kind, source.read_bytes()

    def program(path, source):
        """The program as NAME.real, with the launcher in its place. It starts the real one with the packed libraries."""
        source = Path(source)
        add(path + ".real", source, PROGRAM)
        files[path] = WRAPPER, b""
        origins.append(source)
        for name, library in libraries(source).items():
            add(f"lib64/{name}", library)
            origins.append(library)

    program("usr/bin/python3", Path(sys.executable).resolve())
    program("usr/bin/g++", shutil.which("g++"))
    for name in ("as", "ld"):
        program(f"usr/bin/{name}", shutil.which(name))
    for name in ("cc1plus", "collect2"):
        where = Path(run("g++", f"-print-prog-name={name}").strip())
        program(str(where).lstrip("/"), where)
    plugin = where.with_name("liblto_plugin.so")
    add(str(plugin).lstrip("/"), plugin)
    origins.append(plugin)
    ld = Path("/lib64/ld-linux-x86-64.so.2")
    add("lib64/ld.so", ld, PROGRAM)
    origins.append(ld)
    for name in ("libstdc++.so.6", "libm.so.6", "libc.so.6", "libgcc_s.so.1", "ld-linux.so.2"):
        add(f"lib32/{name}", LIBS / name)
        origins.append(LIBS / name)

    # pawn2native and the part of Python's library it uses.
    for f in (APP / "pawn2native.py", APP / "LICENSE", *(APP / "src").iterdir()):
        if f.is_file():
            add(f"app/{f.relative_to(APP)}", f)
    if a.loader_file:
        add("app/pawn2native-loader.so", a.loader_file)
    library = Path(sysconfig.get_path("stdlib"))
    used = set()
    for script in ("pawn2native.py", "src/amx2cpp.py", "src/hollow.py"):
        finder = modulefinder.ModuleFinder([str(APP / "src"), str(library), str(library / "lib-dynload")], excludes=UNUSED)
        finder.run_script(str(APP / script))
        used |= {Path(m.__file__) for m in finder.modules.values() if m.__file__}
    used |= {library / f"{n}.py" for n in ("site", "os", "codecs", "io", "abc", "stat", "posixpath", "genericpath", "runpy")}
    used |= {library / "encodings" / f"{n}.py" for n in ("__init__", "aliases", "utf_8", "ascii", "latin_1", "utf_8_sig")}
    for f in sorted(used):
        if f.suffix == ".py" and f.is_relative_to(library):
            add(f"usr/lib/{library.name}/{f.relative_to(library)}", f)
    files[f"usr/lib/{library.name}/lib-dynload/README"] = FILE, b"Python looks for this folder.\n"
    origins.append(library / "os.py")

    text = NOTICE
    if shutil.which("dpkg-query"):
        for package, version, source, source_version in packages(dict.fromkeys(origins)):
            text += f"{package} {version}: https://launchpad.net/ubuntu/+source/{source}/{source_version}\n"
            add(f"licences/{package}.txt", Path("/usr/share/doc") / package / "copyright")
        for f in Path("/usr/share/common-licenses").iterdir():
            if f.name.startswith(("GPL-", "LGPL-", "GFDL-")) and not f.is_symlink():
                add(f"licences/{f.name}.txt", f)
    else:
        sys.exit("only works on Ubuntu for now: the licences come from its packages")
    files["licences/README.txt"] = FILE, text.encode()

    with tempfile.TemporaryDirectory() as tmp:
        stub = Path(tmp) / "launcher"
        run("gcc", "-O2", "-Wall", "-static", "-s", HERE / "launcher.c", "-lz", "-o", stub)
        # Compiled Python files, so that every start doesn't do that again.
        for path in [p for p in files if p.startswith("usr/lib/python") and p.endswith(".py")]:
            source = Path(tmp) / "x.py"
            source.write_bytes(files[path][1])
            pyc = py_compile.compile(str(source), str(Path(tmp) / "x.pyc"), path.removeprefix("usr/lib/"), doraise=True,
                                     invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH)
            folder, name = path.rsplit("/", 1)
            files[f"{folder}/__pycache__/{name[:-3]}.{sys.implementation.cache_tag}.pyc"] = FILE, Path(pyc).read_bytes()
        launcher = stub.read_bytes()
    # The wrappers are copies of the launcher, so it comes first.
    body = b"".join(struct.pack("<III", kind, len(path.encode()), len(data)) + path.encode() + data
                    for path, (kind, data) in sorted(files.items())) + struct.pack("<III", END, 0, 0)
    with cf.ThreadPoolExecutor() as pool:  # several gzip streams in a row count as one
        payload = b"".join(pool.map(lambda at: gzip.compress(body[at:at + PART], 9, mtime=0), range(0, len(body), PART)))
    name = hashlib.sha256(launcher + body).hexdigest()[:16].encode()
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_bytes(launcher + payload + struct.pack("<24sQ8s", name, len(launcher), b"P2NPACK1"))
    os.chmod(a.output, 0o755)
    print(f"built {a.output} ({a.output.stat().st_size / 1e6:.1f} MB, {sum(len(d) for _, d in files.values()) / 1e6:.0f} MB unpacked)")


if __name__ == "__main__":
    main()
