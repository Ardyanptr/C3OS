"""Run the C3OS process manager against simulated heap and FreeRTOS calls."""
from pathlib import Path
import subprocess
import tempfile

TOOLS = Path(__file__).resolve().parent
SRC = TOOLS.parent / "src"


def section(path, start, end):
    # Leave out the Arduino headers, OLED driver and unrelated system hooks.
    source = (SRC / path).read_text(encoding="utf-8")
    first = source.index(start)
    return source[first:source.index(end, first)]


def main():
    headers = {
        "app_types.h": section("system16/app.h", "struct AppDesc", "struct HeapInfo")
        + section("component/process_manager.h", "enum ProcessState", "extern void appHeartBeat"),
        "manager.h": section("component/process_manager.cpp", "static void appTaskWrapper",
                             "static bool isCurrentTaskForeground"),
        "heartbeat.h": section("runtime/SystemHooks.inc", "static bool checkAppHeartbeat",
                               "void enable_pm"),
    }
    with tempfile.TemporaryDirectory() as folder:
        for name, source in headers.items():
            (Path(folder) / name).write_text(source, encoding="utf-8")
        binary = Path(folder) / "test.exe"
        subprocess.run(["g++", "-std=c++17", "-I", folder, str(TOOLS / "test_process_manager.cpp"),
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
