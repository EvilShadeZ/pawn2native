#!/usr/bin/env python3
"""Pack pawn2native, Python and g++ into one program that needs nothing installed. Runs on Ubuntu.

  python3 release/build.py out/pawn2native --loader-file pawn2native-loader.so
  python3 release/build.py out/pawn2native.exe --loader-file pawn2native-loader.dll --windows winlibs/mingw32 python-embed

The Windows one takes the unpacked 32-bit msvcrt version of g++ from https://winlibs.com and the "embeddable package" (64-bit) from
https://python.org. It needs g++-mingw-w64-i686, or Wine. The Linux one takes this computer's own Python and g++, so compiled scripts come out the same as with pawn2native.py here. It needs
gcc, zlib1g-dev and the 32-bit libstdc++. The licences of everything packed in go along, see NOTICE below.
"""
import argparse
import concurrent.futures as cf
import gzip
import hashlib
import io
import lzma
import modulefinder
import py_compile
import re
import shutil
import struct
import subprocess
import sys
import sysconfig
import tarfile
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


def add_app(add, loader, extension):
    for f in (APP / "pawn2native.py", APP / "LICENSE", *(APP / "src").iterdir()):
        if f.is_file():
            add(f"app/{f.relative_to(APP)}", f)
    if loader:
        add(f"app/pawn2native-loader{extension}", loader)


def add_common_licences(add):
    for f in Path("/usr/share/common-licenses").iterdir():
        if f.name.startswith(("GPL-", "LGPL-", "GFDL-")) and not f.is_symlink():
            add(f"licences/{f.name}.txt", f)


def entry(kind, path, data):
    return struct.pack("<III", kind, len(path.encode()), len(data)) + path.encode() + data


def finish(output, launcher, payload, files):
    name = hashlib.sha256(launcher + payload).hexdigest()[:16].encode()
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(launcher + payload + struct.pack("<24sQ8s", name, len(launcher), b"P2NPACK1"))
    output.chmod(0o755)
    print(f"built {output} ({output.stat().st_size / 1e6:.1f} MB, {sum(len(d) for _, d in files.values()) / 1e6:.0f} MB unpacked)")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("output", type=Path)
    p.add_argument("--loader-file", type=Path, help="also pack this loader, for --loader")
    p.add_argument("--windows", type=Path, nargs=2, metavar=("MINGW32", "PYTHON"))
    a = p.parse_args()
    if not shutil.which("dpkg-query"):
        sys.exit("only works on Ubuntu for now: the licences come from its packages")
    if a.windows:
        windows(a.output, a.loader_file, *a.windows)
    else:
        linux(a.output, a.loader_file)


def linux(output, loader):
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
    for name in ("cc1plus", "collect2"):
        where = Path(run("g++", f"-print-prog-name={name}").strip())
        program(str(where).lstrip("/"), where)
    for name in ("as", "ld"):  # next to those, where g++ looks before it takes anything installed
        program(f"{where.parent}/{name}".lstrip("/"), shutil.which(name))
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
    add_app(add, loader, ".so")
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
    for package, version, source, source_version in packages(dict.fromkeys(origins)):
        text += f"{package} {version}: https://launchpad.net/ubuntu/+source/{source}/{source_version}\n"
        add(f"licences/{package}.txt", Path("/usr/share/doc") / package / "copyright")
    add_common_licences(add)
    files["licences/README.txt"] = FILE, text.encode()

    with tempfile.TemporaryDirectory() as tmp:
        stub = Path(tmp) / "launcher"
        run("gcc", "-O2", "-Wall", "-static", "-s", HERE / "linux.c", "-lz", "-o", stub)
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
    body = b"".join(entry(kind, path, data) for path, (kind, data) in sorted(files.items())) + entry(END, "", b"")
    with cf.ThreadPoolExecutor() as pool:  # several gzip streams in a row count as one
        payload = b"".join(pool.map(lambda at: gzip.compress(body[at:at + PART], 9, mtime=0), range(0, len(body), PART)))
    finish(output, launcher, payload, files)


WINDOWS_NOTICE = """pawn2native itself is under the MIT licence. This program also contains separate programs and libraries under
their own licences, unchanged:

Python (python folder), Python licence in python/LICENSE.txt: https://www.python.org/downloads/source/

g++ and what it needs (mingw32 folder), from the WinLibs build described below. The sources and how it was built:
https://github.com/brechtsanders/winlibs_mingw and https://github.com/brechtsanders/winlibs_recipes
  GCC (GPL 3 with the runtime library exception): https://ftp.gnu.org/gnu/gcc/
  GNU Binutils (GPL 3): https://sourceware.org/pub/binutils/
  MinGW-w64 (public domain and MIT-like licences): https://sourceforge.net/projects/mingw-w64/files/mingw-w64/mingw-w64-release/
  GMP, MPFR, MPC (LGPL 3): https://gmplib.org https://www.mpfr.org https://www.multiprecision.org
  libiconv and gettext's libintl (LGPL 2.1): https://ftp.gnu.org/gnu/libiconv/ https://ftp.gnu.org/gnu/gettext/
  isl (MIT): https://libisl.sourceforge.io
  zlib (zlib licence): https://zlib.net
  Zstandard (BSD): https://github.com/facebook/zstd

You have a right to the source code of the GPL and LGPL ones. If a link stops working, ask at
https://github.com/EvilShadeZ/pawn2native/issues.

"""


# Next to a program that has none inside, Windows reads this file: without it, folder names with letters outside the
# computer's own code page (a user called Jānis on an English Windows) don't work.
MANIFEST = b"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <application xmlns="urn:schemas-microsoft-com:asm.v3">
    <windowsSettings><activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage></windowsSettings>
  </application>
</assembly>
"""


def dlls(program):
    return re.findall(r"DLL Name: (\S+)", run("objdump", "-p", program))


def windows(output, loader, mingw, python):
    files, first = {}, {}

    def add(path, source, to=files):
        to[path] = FILE, source.read_bytes()

    libexec = next((mingw / "libexec/gcc/i686-w64-mingw32").iterdir())
    version = libexec.name
    programs = [mingw / f"bin/{n}.exe" for n in ("g++", "as", "ld")]
    programs += [libexec / n for n in ("cc1plus.exe", "collect2.exe", "liblto_plugin.dll")]
    for f in programs:  # grows while the DLLs that the DLLs need are found
        add(f"mingw32/{f.relative_to(mingw).as_posix()}", f)
        if f.suffix == ".exe" and b"activeCodePage" not in f.read_bytes():
            files[f"mingw32/{f.relative_to(mingw).as_posix()}.manifest"] = FILE, MANIFEST
        programs += [d for d in (mingw / "bin" / name for name in dlls(f)) if d.exists() and d not in programs]
    add(f"mingw32/lib/gcc/i686-w64-mingw32/{version}/libgcc.a", mingw / f"lib/gcc/i686-w64-mingw32/{version}/libgcc.a")
    for name in ("msvcrt", "kernel32", "ucrtbase"):
        add(f"mingw32/i686-w64-mingw32/lib/lib{name}.a", mingw / f"i686-w64-mingw32/lib/lib{name}.a")
    add_app(add, loader, ".dll")
    add_common_licences(add)
    files["licences/README.txt"] = FILE, (WINDOWS_NOTICE + (mingw / "version_info.txt").read_text()).encode()

    # Python as it was signed by its makers, only the parts in use.
    library = next(python.glob("python3??.zip")).stem
    for name in ("python.exe", f"{library}.dll", f"{library}.zip", *(f.name for f in python.glob("vcruntime140*.dll")), "_lzma.pyd", "LICENSE.txt"):
        add(f"python/{name}", python / name, first)
    first[f"python/{library}._pth"] = FILE, f"{library}.zip\r\n.\r\n..\\app\\src\r\n".encode()
    add("python/unpack.py", HERE / "unpack.py", first)

    rest = io.BytesIO()
    with tarfile.open(fileobj=rest, mode="w") as tar:
        for path, (_, data) in sorted(files.items()):
            info = tarfile.TarInfo(path)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    everything = files | first
    rest = rest.getvalue()
    with cf.ThreadPoolExecutor() as pool:  # several xz streams in a row count as one
        first["rest.tar.xz"] = FILE, b"".join(pool.map(lambda at: lzma.compress(rest[at:at + 2 * PART], preset=9), range(0, len(rest), 2 * PART)))
    payload = b"".join(entry(kind, path, data) for path, (kind, data) in first.items()) + entry(END, "", b"")
    with tempfile.TemporaryDirectory(dir=output.resolve().parent) as tmp:
        exe = Path(tmp) / "launcher.exe"
        gcc = ["i686-w64-mingw32-gcc"] if shutil.which("i686-w64-mingw32-gcc") else ["wine", mingw / "bin/gcc.exe"]
        run(*gcc, "-O2", "-Wall", "-municode", "-static", "-s", HERE / "windows.c", "-o", exe)
        launcher = exe.read_bytes()
    finish(output, launcher, payload, everything)


if __name__ == "__main__":
    main()
