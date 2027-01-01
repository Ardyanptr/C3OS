"""Build and exercise the firmware modules on a host with G++17."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
includes = ["-IC3OS/tools/c3vm_host", "-IC3OS/tools/c3ec_host", "-IC3RP2040/src", "-IC3OS/src"]
tests = {
    "cpu": ["C3RP2040/src/C3VM.cpp", "C3RP2040/test/test_c3vm/main.cpp"],
    "protocol": ["C3OS/tools/test_c3ec.cpp"],
    "bus": [*includes, "C3OS/tools/test_c3ec_link.cpp"],
    "guest": [*includes, "C3OS/tools/test_c3vm_link.cpp"],
    "gui": ["-IC3OS/tools/c3vm_gui", *includes, "C3OS/tools/test_c3vm_gui.cpp"],
}
with tempfile.TemporaryDirectory() as tmp:
    for name, args in tests.items():
        target = Path(tmp) / (name + ".exe")
        subprocess.run(["g++", "-std=c++17", "-O2", *args, "-o", target], cwd=root, check=True)
        subprocess.run([target], cwd=root, check=True, timeout=30)
