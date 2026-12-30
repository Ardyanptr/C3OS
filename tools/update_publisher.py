"""C3OS file release publisher. Preview and CI never push or flash hardware."""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[1]
SLUG = "Ardyanptr/C3OS"
RAW = f"https://raw.githubusercontent.com/{SLUG}"
MANIFEST = "data/cfg/update.json"
VERSION = "releases/c3os-version.json"
PENDING = "refs/c3os/pending-publish"
WORKFLOW = ".github/workflows/check-update.yml"
TOOLS = (WORKFLOW, "tools/check_boot.c", "tools/update_publisher.py",
         "tools/test_update_publisher.py", "tools/publisher_gui.py", "docs/Publisher.md")
REQUIRED = {"data/init.lua", "data/security/troops.lua", "data/lib/ui.lua",
            "data/systemd/rclocal.lua"}
PREFS = "data/cfg/user_prefs.lua"
BOARD = {"2": ("ESP8266C3", "esp12e", "firmware.bin"),
         "3": ("C3RP2040", "pico", "firmware.uf2")}


class Stop(Exception):
    pass


def require(condition, message):
    if not condition:
        raise Stop(message)


def git(*args, repo=None, env=None, data=None, binary=False):
    result = subprocess.run(["git", *args], cwd=repo or ROOT, env=env,
                            input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise Stop(result.stderr.decode(errors="replace").strip() or f"Git gagal: {args[0]}")
    return result.stdout if binary else result.stdout.decode(errors="replace").rstrip("\r\n")


def blob(ref, path, **kw):
    return git("show", f"{ref}:{path}", binary=True, **kw)


def names(ref, **kw):
    return set(filter(None, git("ls-tree", "-r", "--name-only", "-z", ref, "data", **kw).split("\0")))


def managed(path):
    return path in REQUIRED or bool(re.fullmatch(
        r"data/(lib|commands|systemd)/[a-zA-Z0-9_./ -]+\.lua", path))


def safe_name(path):
    return (len(path.encode()) <= 95 and all(
        re.fullmatch(r"[a-zA-Z0-9_ -][a-zA-Z0-9_. -]*", part) and
        not part.endswith((" ", ".")) for part in path.split("/")))


def version_after(old):
    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)([A-Za-z]*)", old)
    require(match, "Versi lama tidak dikenali")
    a, b, n, suffix = match.groups()
    require(max(int(a), int(b), int(n)+1) <= 2147483647, "Versi di luar batas parser C3")
    return f"{a}.{b}.{str(int(n)+1).zfill(len(n))}{suffix}"


def encode(obj):
    return (json.dumps(obj, separators=(",", ":"), ensure_ascii=False) + "\n").encode()


def metadata(old, title):
    require(0 < len(title.encode()) <= 60 and title.isprintable(), "Judul harus 1..60 byte")
    return {"ver": version_after(old["ver"]), "wn": title, "file_updated": "/init.lua"}


def build_manifest(info, revision, files):
    require(re.fullmatch("[0-9a-f]{40}", revision), "Commit tidak valid")
    items = []
    for path, data in sorted(files.items()):
        require(managed(path) and safe_name(path), f"Path ditolak: {path!r}")
        require(0 < len(data) <= 256*1024, f"Ukuran tidak aman: {path}")
        items.append({"local_path": path[4:], "url": f"{RAW}/{revision}/{quote(path)}",
                      "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
    require(REQUIRED <= files.keys(), "File boot tidak lengkap")
    result = {**info, "commit": revision, "updates_file": items,
              "updates_config": {"local_path": "/cfg/update.json",
                                 "url": f"{RAW}/{revision}/{VERSION}"}}
    # Conservative bound for ArduinoJson slots and copied strings on ESP32-C3.
    require(len(encode(result)) + 80 * len(items) + 192 <= 4096,
            "Manifest melebihi anggaran 4096 byte updater lama")
    require(sum(len(b) for b in files.values()) < 960*1024,
            "Paket melebihi partisi LittleFS")
    return result


@contextlib.contextmanager
def index(repo, ref):
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp) / "index"))
        git("read-tree", ref, repo=repo, env=env)
        yield env


def snapshot(repo, paths):
    with index(repo, "HEAD") as env:
        git("add", "-A", "--", *paths, repo=repo, env=env)
        return git("write-tree", repo=repo, env=env)


def changes(repo, old, new, paths, detail):
    opts = dict(repo=repo)
    def diff(*args):
        return git("diff", "--no-ext-diff", "--no-textconv", "--no-renames",
                   *args, old, new, "--", *paths, **opts)
    rows = diff("--name-status", "-z").split("\0")
    changed = dict(zip(rows[1::2], rows[::2]))
    counts = diff("--numstat", "-z").split("\0")
    print(f"\nA baru | M berubah | D dihapus | ! boot penting")
    for item in filter(None, counts):
        plus, minus, path = item.split("\t", 2)
        label = "biner" if plus == "-" else f"+{plus} -{minus}"
        flag = "!" if path in REQUIRED else " "
        print(f"{flag} [{changed[path]}] {label:>12}  {path!r}")
    print(diff("--shortstat") or "Tidak ada perubahan.")
    if detail and changed:
        patch = diff("--no-color", "--unified=3")
        print("".join(c if c in "\n\t" or c.isprintable() else "?" for c in patch))
    return changed


def read_files(tree):
    available = names(tree)
    require(REQUIRED | {PREFS} <= available, "File boot hilang: " +
            ", ".join(sorted((REQUIRED | {PREFS}) - available)))
    result = {}
    for path in sorted(available):
        if not managed(path) and path != PREFS:
            continue
        require(safe_name(path), f"Nama file tidak aman: {path!r}")
        require(git("ls-tree", tree, "--", path).startswith("100"), f"Bukan file: {path}")
        data = blob(tree, path)
        require(data.strip() and b"\0" not in data and len(data) <= 256*1024,
                f"File kosong, biner, atau terlalu besar: {path}")
        data.decode("utf-8")
        require(not re.search(rb"(?m)^(<<<<<<< |=======\r?$|>>>>>>> )", data),
                f"Konflik Git dalam {path}")
        result[path] = data
    return result


def check_boot(files, exercise=False):
    cc = shutil.which("gcc") or shutil.which("cc")
    require(cc, "GCC tidak ditemukan. Instal GCC / MSYS2 dan masukkan ke PATH.")
    lua = ROOT / "lib/lua/src"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "boot-check.exe"
        subprocess.run([cc, "-DLUA_32BITS", "-DLUA_USE_C89_NUMBERS", "-I", str(lua),
                        str(ROOT / "tools/check_boot.c"), *map(str, sorted(lua.glob("*.c"))),
                        "-lm", "-o", str(exe)], check=True, timeout=120)
        for name, data in files.items():
            dest = Path(tmp) / name[5:]
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
        command = [str(exe), *(path[4:] for path in files)]
        sys.stdout.flush()
        subprocess.run(command, cwd=tmp, check=True, timeout=6)
        if exercise:
            hook = Path(tmp) / "systemd/rclocal.lua"
            for broken in ("return (", "while true do end", "error('startup')", "return false"):
                hook.write_text(broken, encoding="ascii")
                failure = subprocess.run(command, cwd=tmp, capture_output=True, timeout=6)
                require(failure.returncode in (1, 2), f"Uji boot negatif gagal: {broken}")
            print("OK: empat simulasi boot rusak ditolak.")
    print(f"OK: sintaks {len(files)} Lua dan simulasi init. Hardware belum diuji.")


def previous(tree="HEAD"):
    old = json.loads(blob(tree, MANIFEST))
    baseline = old.get("commit") or git("log", "-1", "--format=%H", tree, "--", MANIFEST)
    require(re.fullmatch("[0-9a-f]{40}", baseline), "Baseline tidak valid")
    git("merge-base", "--is-ancestor", baseline, tree)
    return old, baseline


def validate(tree, old, exercise=False):
    files = read_files(tree)
    check_boot(files, exercise)
    del files[PREFS]  # Test the preferences contract, never overwrite user preferences.
    removed = {x["local_path"] for x in old["updates_file"]} - {x[4:] for x in files}
    require(not removed, "Updater C3 belum dapat menghapus: " + ", ".join(sorted(removed)))
    return files


def ci():
    old = json.loads(blob("HEAD", MANIFEST))
    files = validate("HEAD", old, exercise=True)
    if old.get("commit"):
        pin = old["commit"]
        require(re.fullmatch("[0-9a-f]{40}", pin), "Pin tidak valid")
        git("merge-base", "--is-ancestor", pin, "HEAD")
        info = json.loads(blob(pin, VERSION))
        pinned = read_files(pin)
        del pinned[PREFS]
        require(build_manifest(info, pin, pinned) == old, "Manifest tidak cocok dengan Git")
        if os.environ.get("GITHUB_REF_NAME", "").startswith("publish/"):
            require(git("rev-parse", "HEAD^") == pin and files == pinned,
                    "Snapshot kandidat tidak sesuai")
    else:
        require(not os.environ.get("GITHUB_REF_NAME", "").startswith("publish/"),
                "Kandidat tanpa commit pin")
    print("CI OK")

def stable():
    repo = ROOT
    require(git("branch", "--show-current", repo=repo) == "main", "Publisher membutuhkan branch main")
    allowed = (f"https://github.com/{SLUG}.git", f"https://github.com/{SLUG}",
               f"git@github.com:{SLUG}.git")
    require(git("remote", "get-url", "--push", "--all", "origin", repo=repo) in allowed and
            git("remote", "get-url", "origin", repo=repo) in allowed, "Cek URL origin C3OS")
    for marker in ("MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD", "rebase-merge", "rebase-apply"):
        require(not (repo / git("rev-parse", "--git-path", marker)).exists(),
                "Selesaikan operasi Git yang sedang berjalan terlebih dahulu.")
    require(not git("diff", "--cached", "--name-only", repo=repo),
            "Ada perubahan staged. Commit atau unstage sendiri dahulu.")
    head = git("rev-parse", "HEAD", repo=repo)
    require(git("ls-remote", "origin", "refs/heads/main", repo=repo).split()[0] == head,
            "HEAD berbeda dari origin/main. Sinkronkan dulu, jangan force push.")
    return head


def add_blob(env, path, data):
    sha = git("hash-object", "-w", "--stdin", data=data)
    git("update-index", "--add", "--cacheinfo", f"100644,{sha},{path}", env=env)


def make_release(head, tree, files, info):
    # Keep the caller's working tree and staging index untouched until promotion.
    with index(ROOT, head) as env:
        for path, data in files.items():
            add_blob(env, path, data)
        for path in TOOLS:
            require(git("ls-tree", tree, "--", path).startswith("100"), f"Tool hilang: {path}")
            add_blob(env, path, blob(tree, path))
        add_blob(env, VERSION, encode(info))
        first = git("commit-tree", git("write-tree", env=env), "-p", head,
                    "-m", "Stage C3OS files " + info["ver"])
        manifest = build_manifest(info, first, files)
        add_blob(env, MANIFEST, encode(manifest))
        release = git("commit-tree", git("write-tree", env=env), "-p", first,
                      "-m", f"Release {info['ver']} {info['wn']}")
    return release


def prepare(publish=False, detail=False, ask=None):
    ask = ask or input
    head = stable() if publish else git("rev-parse", "HEAD")
    old, base = previous()
    print(f"Baseline {base[:12]} | versi {old['ver']} | HEAD {head[:12]}")
    tree = snapshot(ROOT, ["data", *TOOLS])
    delta = changes(ROOT, base, tree, ["data"], False)
    include = [p for p in delta if managed(p)]
    excluded = [p for p in delta if p not in include and p != MANIFEST]
    for path in excluded:
        print(f"DI LUAR PAKET: {path!r}")
    if include and (detail or publish):
        changes(ROOT, base, tree, include, True)
    print("\nPerubahan alat admin yang juga akan dikirim ke repo, bukan ke perangkat:")
    changes(ROOT, head, tree, list(TOOLS), detail)
    require(blob(tree, MANIFEST) == blob(head, MANIFEST), "Jangan edit update.json secara manual")
    require(blob(tree, PREFS) == blob(head, PREFS), "Preferensi lokal berubah. Periksa sebelum rilis.")
    require(not [p for p in include if delta[p] == "D"], "Penghapusan Lua belum didukung C3.")
    files = validate(tree, old)
    title = ask("Judul rilis: ").strip() if publish else "Preview"
    info = metadata(old, title)
    manifest = build_manifest(info, head, files)
    print(f"\n{old['ver']} -> {info['ver']} | {len(files)} file | "
          f"{sum(map(len, files.values()))} byte + metadata | manifest {len(encode(manifest))} byte")
    for item in manifest["updates_file"]:
        print(f"{item['sha256'][:12]}  {item['size']:7}  {item['local_path']}")
    print("C3 baru hanya mengunduh file berbeda. Cek ruang dan uji board cadangan.")
    if not publish:
        print("Preview selesai. Tidak ada push atau upload.")
        return
    require(include, "Tidak ada perubahan file terkelola sejak rilis terakhir.")
    require(not excluded, "Pisahkan perubahan di luar paket terlebih dahulu.")
    require(not (ROOT / VERSION).is_symlink() and not (ROOT / VERSION).parent.is_symlink(),
            "Tautan simbolis pada metadata ditolak")
    require(not (ROOT / VERSION).exists() or (ROOT / VERSION).read_bytes().replace(b"\r\n", b"\n")
            == blob(head, VERSION), "Metadata versi lokal berubah")
    if ask("Ketik KIRIM untuk push kandidat ke GitHub (belum main): ").strip() != "KIRIM":
        return
    require(stable() == head and snapshot(ROOT, ["data", *TOOLS]) == tree,
            "Sumber berubah selama review. Ulangi preview.")
    release = make_release(head, tree, files, info)
    git("update-ref", PENDING, release)
    promote(release, ask)


def check_actions(release, branch):
    url = f"https://api.github.com/repos/{SLUG}/actions/runs?head_sha={release}&event=push"
    headers = {"Accept": "application/vnd.github+json", "User-Agent": "C3OS-Publisher"}
    token = os.environ.get("GH_TOKEN")
    if token:
        headers["Authorization"] = "Bearer " + token
    for attempt in range(24):
        if attempt:
            time.sleep(10)
        request = urllib.request.Request(url, headers=headers)
        with urllib.request.urlopen(request, timeout=15) as response:
            runs = json.load(response)["workflow_runs"]
        checks = [run for run in runs if run["path"] == WORKFLOW and
                  run["head_branch"] == branch and run["head_sha"] == release and
                  run["event"] == "push"]
        if checks:
            run = max(checks, key=lambda x: x["id"])
            print(run["html_url"], run["status"], flush=True)
            if run["status"] == "completed":
                require(run["conclusion"] == "success", "Validasi GitHub gagal. Main tidak berubah.")
                return
        else:
            print("Menunggu GitHub Actions...", flush=True)
    raise Stop("CI belum selesai. Gunakan menu lanjutkan kandidat.")


def promote(release, ask=None):
    ask = ask or input
    base = git("rev-parse", release + "^^")
    require(stable() == base, "Kandidat kedaluwarsa. Buat kandidat baru.")
    branch = "publish/" + release[:16]
    print(f"Kandidat {release}\nJika koneksi terputus gunakan menu lanjutkan kandidat.", flush=True)
    git("push", "origin", f"{release}:refs/heads/{branch}")
    check_actions(release, branch)
    data = json.loads(blob(release, MANIFEST))
    print(f"CI lulus: {data['ver']} {data['wn']}")
    changed = changes(ROOT, base, release, ["."], False)
    require(set(changed) <= set(TOOLS) | {MANIFEST, VERSION} |
            {"data"+item["local_path"] for item in data["updates_file"]},
            "Ada path di luar daftar rilis")
    print(f"Periksa diff final: https://github.com/{SLUG}/compare/{base}...{release}")
    phrase = "RILIS " + data["ver"]
    if ask(f"Ketik {phrase} untuk push ke main: ").strip() != phrase:
        print("Kandidat disimpan. Main tidak berubah.")
        return
    require(stable() == base, "Main berubah saat menunggu CI")
    source = snapshot(ROOT, ["data", *TOOLS, "releases"] if (ROOT/"releases").exists()
                      else ["data", *TOOLS])
    for name in (VERSION, MANIFEST):
        path = ROOT / name
        require(not path.is_symlink() and not path.parent.is_symlink(), "Path metadata tidak aman")
        tracked = git("ls-tree", base, "--", name)
        if (path.exists() != bool(tracked) or git("ls-tree", source, "--", name) != tracked):
            raise Stop("Metadata lokal berubah; rilis dibatalkan.")
    require(not git("diff", "--name-only", source, release, "--", "data", *TOOLS,
                    ":(exclude)" + MANIFEST), "File berubah. Buat kandidat baru.")
    git("push", "origin", f"{release}:refs/heads/main")
    print("Main berhasil diperbarui di GitHub.", flush=True)
    # Fast-forward the local ref. Never reset or replace a user's entire worktree.
    require(not git("diff", "--cached", "--name-only"), "Index berubah. Sinkronkan lokal secara manual.")
    git("update-ref", "refs/heads/main", release, base)
    git("restore", "--source=" + release, "--staged", "--", *changed)
    git("restore", "--source=" + release, "--worktree", "--", MANIFEST, VERSION)
    git("update-ref", "-d", PENDING, release)
    print(f"Rilis selesai: {data['ver']}")


def upload_usb(selected):
    """GUI upload. Pass only selected targets and resolved ports to the batch file."""
    require(selected and set(selected) <= {"1", "2", "3"}, "Pilihan USB tidak valid")
    root = ROOT.parent
    require((root / "Upload-Semua.bat").is_file(), "Upload-Semua.bat tidak ditemukan")
    choice = "".join(k for k in "123" if k in selected)
    env = dict(os.environ, C3_PUBLISH_BOARDS=choice, C3_DIRECT_UPLOAD="1")
    ports = {}
    for k in choice:
        if k == "3" or not selected[k]:
            continue
        port = selected[k].upper().removeprefix("COM")
        require(re.fullmatch(r"[1-9][0-9]*", port), "Port harus berupa nomor COM, misalnya COM5")
        ports[k] = "COM" + port
    missing = [k for k in choice if k != "3" and k not in ports]
    if missing:
        pio = Path.home()/".platformio/penv/Scripts/pio.exe"
        devices = json.loads(subprocess.check_output(
            [str(pio) if pio.exists() else "pio", "device", "list", "--json-output"], cwd=root))
        usb = {d["port"].upper(): d["hwid"].upper() for d in devices
               if "VID:PID=" in (d.get("hwid") or "").upper()
               and "VID:PID=2E8A:" not in d["hwid"].upper()
               and d["port"].upper() not in ports.values()}
        for k in missing:
            matches = [p for p, hw in usb.items() if ("VID:PID=303A:" in hw) == (k == "1")]
            if len(usb) == 1 and len(missing) == 1:
                matches = list(usb)
            require(len(matches) == 1, "Port USB tidak jelas. Isi nomor COM untuk ESP yang dicentang.")
            ports[k] = matches[0]
    require(len(set(ports.values())) == len(ports), "Kedua ESP harus memakai port berbeda")
    for k, port in ports.items():
        env["C3_PORT_" + k] = port
    subprocess.run(["cmd.exe", "/d", "/c", "Upload-Semua.bat"], cwd=root, env=env,
                   stdin=subprocess.DEVNULL, check=True)


def boards(choice=None, ask=None, separate_console=False):
    ask = ask or input
    root = ROOT.parent
    require((root/"Upload-Semua.bat").is_file(), "Buka dari workspace lengkap bersama Upload-Semua.bat")
    choice = choice or ask("2 ESP8266 | 3 RP2040 | 23 keduanya: ").strip()
    require(choice in BOARD or choice == "23", "Pilihan tidak valid")
    pio = Path.home()/".platformio/penv/Scripts/pio.exe"
    targets = []
    for key in choice:
        project, env, artifact = BOARD[key]
        paths = [project+"/src", project+"/platformio.ini", "shared"]
        for folder in ("lib", "include"):
            if (root/project/folder).exists():
                paths.append(project+"/"+folder)
        ref = "refs/c3os/usb/" + project
        prior = git("for-each-ref", "--format=%(objectname)", ref, repo=root)
        tree = snapshot(root, paths)
        print(project, "vs upload lokal terakhir" if prior else "vs HEAD repo induk")
        changes(root, prior or "HEAD", tree, paths, True)
        sys.stdout.flush()
        subprocess.run([str(pio) if pio.exists() else "pio", "run", "-d", str(root/project),
                        "-e", env], check=True, cwd=root)
        image = root/project/".pio"/"build"/env/artifact
        payload = image.read_bytes()
        require(len(payload)>32 and (payload[0]==0xe9 if key=="2" else
                len(payload)%512==0 and payload[:8]==b"UF2\nWQ]\x9e"), "Format firmware tidak valid")
        print(f"{project}: {len(payload)} bytes SHA256={hashlib.sha256(payload).hexdigest()}")
        targets.append((ref, tree, paths))
    if ask("Ketik USB untuk upload lokal tanpa GitHub: ").strip() != "USB":
        return
    for _, tree, paths in targets:
        require(tree == snapshot(root, paths), "Sumber berubah. Ulangi review.")
    if separate_console:
        print("Ikuti instruksi sambungan di jendela Upload-Semua.", flush=True)
    subprocess.run(["cmd.exe", "/d", "/c", "Upload-Semua.bat"], cwd=root,
                   env=dict(os.environ, C3_PUBLISH_BOARDS=choice), check=True,
                   creationflags=subprocess.CREATE_NEW_CONSOLE if separate_console else 0)
    for ref, tree, _ in targets:
        git("update-ref", ref, tree, repo=root)
    print("Upload lokal selesai. Tidak ada push.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ci", action="store_true")
    parser.add_argument("--preview", action="store_true")
    parser.add_argument("--diff", action="store_true")
    opts = parser.parse_args()
    if opts.ci:
        ci()
        return
    if opts.preview or opts.diff:
        prepare(detail=opts.diff)
        return
    print("\nC3OS | PUBLISHER\n1  Preview dan tes boot\n2  Review diff lengkap\n"
          "3  Buat kandidat GitHub\n4  Lanjutkan kandidat\n5  Firmware USB ESP8266 / RP2040\nQ  Keluar")
    choice = input("Pilihan: ").strip().upper()
    if choice in ("1", "2", "3"):
        prepare(publish=choice == "3", detail=choice == "2")
    elif choice == "4":
        promote(git("rev-parse", "--verify", PENDING))
    elif choice == "5":
        boards()
    elif choice != "Q":
        raise Stop("Pilihan tidak valid")


if __name__ == "__main__":
    try:
        main()
    except (Stop, OSError, ValueError, KeyError, TypeError, IndexError, subprocess.SubprocessError,
            EOFError, KeyboardInterrupt) as error:
        print(f"\nSTOP: {error}", file=sys.stderr)
        sys.exit(1)

