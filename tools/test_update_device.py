"""Build host tests with the ArduinoJson headers installed by PlatformIO."""
import subprocess
import tempfile
from pathlib import Path
import update_publisher as pub

root = pub.ROOT
headers = root / ".pio/libdeps/esp32-c3-devkitc-02/ArduinoJson/src"
files = {p.relative_to(root).as_posix(): p.read_bytes()
         for p in (root / "data").rglob("*.lua")
         if pub.managed(p.relative_to(root).as_posix())}
files["data/commands/spaced name.lua"] = b"return true"
manifest = pub.build_manifest(pub.metadata({"ver": "1.1.0011b"}, "Test"), "a"*40, files)
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "test_update.exe"
    subprocess.run(["g++", "-std=c++17", "-I", headers, "-I", root / "src/system16",
                    root / "tools/test_update_device.cpp", "-o", exe], check=True)
    subprocess.run([exe], input=pub.encode(manifest), check=True)
