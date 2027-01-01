"""Build and run the Prism engine with the vendored Lua sources on a host with GCC."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import os


def main():
    root = Path(__file__).resolve().parents[1]
    lua = root / "lib/lua/src"
    flags = ["-DLUA_32BITS", "-DLUA_USE_C89_NUMBERS"]
    with TemporaryDirectory() as work:
        run(["gcc", "-O1", *flags, "-c", *map(str, sorted(lua.glob("*.c")))],
            cwd=work, check=True)
        binary = Path(work) / ("prism.exe" if os.name == "nt" else "prism")
        run(["g++", "-std=c++17", "-O1", *flags, "-Itools/prism_host",
             "-Isrc/system16/prism", "-Ilib/lua/src", "tools/prism_host/lifecycle.cpp",
             *map(str, Path(work).glob("*.o")), "-o", str(binary)], cwd=root, check=True)
        run([str(binary)], cwd=root, check=True, timeout=30)


if __name__ == "__main__":
    main()
