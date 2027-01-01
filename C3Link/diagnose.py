"""Read-only C3Link install diagnostics for an already authorized Android device."""
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys

package = "id.c3os.link"
apk = Path(__file__).with_name("C3Link.apk")
adb = shutil.which("adb") or r"C:\scrcpy\adb.exe"

def run(*args):
    result = subprocess.run([adb, *args], capture_output=True, text=True,
                            encoding="utf-8",errors="replace",timeout=20)
    if result.returncode:
        raise RuntimeError("ADB gagal. Periksa sambungan HP dan status otorisasi.")
    return result.stdout

def diagnosis():
    raw = apk.read_bytes()
    print("C3Link.apk:", len(raw), "byte")
    print("SHA-256:",hashlib.sha256(raw).hexdigest())
    if not Path(adb).is_file():
        print("ADB tidak ditemukan.")
        return
    devices = [l.split()[0] for l in run("devices").splitlines() if l.strip().endswith("\tdevice")]
    if len(devices)!=1:
        print("Perlu satu HP terhubung dengan ADB yang sudah diizinkan.")
        return
    def shell(*args):
        return run("-s",devices[0],"shell",*args)
    print("Android API:",shell("getprop","ro.build.version.sdk").strip())
    current = shell("pm","list","packages","--show-versioncode","--user","current",package)
    print("Status:",current.strip() or "Belum terpasang pada profil ini")
    # Only collect package-manager messages for this app. Never dump phone logs to disk.
    rows = shell("logcat","-d","-t","5000","-v","brief","PackageManager:V",
                 "PackageInstaller:V","PackageInstallerSession:V","PackageManagerService:V",
                 "InstallPackageHelper:V","PackageInstallerActivity:V","*:S")
    found = set()
    for line in rows.splitlines():
        if package in line or "c3link" in line.lower():
            found.update(re.findall(r"INSTALL_(?:FAILED|PARSE_FAILED)_[A-Z0-9_]+",line))
    print("Hasil:",", ".join(sorted(found)) or "Tidak ada kode kegagalan spesifik C3Link di log.")
    # Only request checksums for matching files in the standard Download folder.
    remote = shell("for f in /sdcard/Download/C3Link*.apk; do if [ -f \"$f\" ]; then sha256sum \"$f\"; fi; done")
    for line in remote.splitlines():
        match = re.fullmatch(r"([0-9a-f]{64})\s+/sdcard/Download/(C3Link[^/]*\.apk)",line,re.I)
        if match:
            value,name = match.groups()
            print(name, "sama dengan APK PC" if value==hashlib.sha256(raw).hexdigest() else "berbeda dari APK PC")

if __name__=="__main__":
    try:
        diagnosis()
    except (RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
        print(exc)
        sys.exit(1)
