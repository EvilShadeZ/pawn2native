"""Second half of unpacking on Windows, started once by windows.c: everything that isn't Python itself."""
import os
import sys
import tarfile

folder = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
archive = os.path.join(folder, "rest.tar.xz")
try:
    with tarfile.open(archive) as tar:
        tar.extractall(folder, filter="data")
except (OSError, EOFError, tarfile.TarError) as e:
    sys.exit(f"pawn2native: {e}")
os.remove(archive)
open(os.path.join(folder, "done"), "w").close()
