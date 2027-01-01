"""Convert local MP4 clips and append them to the public C3Video Pages catalog."""

import filecmp
import json
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory
import threading
import time
import tkinter as tk
from tkinter import filedialog, ttk
from urllib.error import URLError
from urllib.request import Request, urlopen
import webbrowser

from c3video_export import CATALOG_LIMIT, catalog_bytes, export_video
from c3video_server import DEFAULT_FOLDER, FPS


REPOSITORY = "https://github.com/Ardyanptr/C3OS.git"
BRANCH = "gh-pages"
PAGES_URL = "https://ardyanptr.github.io/C3OS/"
GIT_FILE_LIMIT = 100 * 1024 * 1024
PAGES_SITE_LIMIT = 1_000_000_000
PROJECT_ROOT = Path(__file__).resolve().parents[1]
VIDEO_PATH = re.compile(r"/v/[A-Za-z0-9_-]+\.c3v", re.ASCII)


def git(*args, cwd=None, check=True, timeout=180):
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0")
    for key in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR"):
        env.pop(key, None)
    result = subprocess.run(
        ["git", *map(str, args)], cwd=cwd, env=env, capture_output=True,
        text=True, encoding="utf-8", errors="replace", timeout=timeout,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    if check and result.returncode:
        raise RuntimeError(result.stderr.strip() or result.stdout.strip() or f"Git {args[0]} gagal.")
    return result


def load_catalog(path):
    if path.is_symlink() or path.stat().st_size > CATALOG_LIMIT:
        raise ValueError("Katalog Pages tidak dapat dipakai atau melebihi 8 KiB.")
    entries = json.loads(path.read_bytes())
    if not isinstance(entries, list) or any(
        not isinstance(entry, dict) or not isinstance(entry.get("title"), str)
        or not isinstance(entry.get("url"), str) or not VIDEO_PATH.fullmatch(entry["url"])
        for entry in entries
    ):
        raise ValueError("Format katalog di gh-pages tidak dikenali.")
    return entries


def encode_selection(sources, directory, report):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise OSError("FFmpeg belum ada di PATH.")
    encoded = {}
    for index, source in enumerate(sources, 1):
        source = Path(source)
        if source.suffix.lower() != ".mp4" or not source.is_file():
            raise ValueError(f"Pilih file MP4 yang tersedia: {source.name}")
        report(f"Konversi {index}/{len(sources)}: {source.name}")
        partial = directory / "encoding.part"
        name = export_video(ffmpeg, source, partial, max_bytes=GIT_FILE_LIMIT) + ".c3v"
        if name in encoded:
            partial.unlink()
        else:
            partial.rename(directory / name)
            encoded[name] = {"title": source.stem, "url": "/v/" + name}
    return encoded


def append_catalog(checkout, staging, encoded, report):
    catalog = checkout / "catalog.json"
    entries = load_catalog(catalog)
    media = checkout / "v"
    if media.is_symlink() or not media.is_dir():
        raise ValueError("Folder v di gh-pages tidak dapat dipakai.")
    known = {item["url"] for item in entries}
    titles = {item["title"] for item in entries}
    changed = []
    existing_size = sum(
        (checkout / name).lstat().st_size
        for name in git("ls-files", "-z", cwd=checkout).stdout.split("\0") if name
    ) - catalog.stat().st_size
    for name, item in encoded.items():
        url = item["url"]
        file = media / name
        source = staging / name
        if file.is_symlink() or (file.exists() and not filecmp.cmp(source, file, shallow=False)):
            raise ValueError(f"File di Pages berbeda dari hasil konversi: {name}")
        if not file.exists():
            shutil.copyfile(source, file)
            changed.append("v/" + name)
            existing_size += source.stat().st_size
        if url in known:
            report(f"Sudah ada: {item['title']}")
            continue
        title = item["title"]
        suffix = 2
        while title in titles:
            title = f"{item['title']} ({suffix})"
            suffix += 1
        entries.append({"title": title, "url": url})
        titles.add(title)
        known.add(url)
        changed.append("catalog.json")
    payload = catalog_bytes(entries)
    if len(payload) > CATALOG_LIMIT:
        raise ValueError("Katalog akan melebihi 8 KiB. Kurangi jumlah video atau pendekkan judul.")
    if existing_size + len(payload) > PAGES_SITE_LIMIT:
        raise ValueError("Ukuran situs akan melebihi batas GitHub Pages.")
    if "catalog.json" in changed:
        catalog.write_bytes(payload)
    return sorted(set(changed))


def publish(sources, report, remote=REPOSITORY):
    """Return the asset URLs after an ordinary fast-forward push or a no-op."""
    if not sources:
        raise ValueError("Belum ada file yang dipilih.")
    if not shutil.which("git"):
        raise OSError("Git belum ada di PATH.")
    with TemporaryDirectory(prefix="c3video-pages-") as temporary:
        work = Path(temporary)
        staging = work / "staging"
        staging.mkdir()
        encoded = encode_selection(sources, staging, report)
        expected = [item["url"] for item in encoded.values()]
        for attempt in range(3):
            checkout = work / f"checkout-{attempt}"
            report("Mengambil katalog terbaru dari gh-pages…")
            git("clone", "--depth", "1", "--single-branch", "--branch", BRANCH,
                "--no-tags", "--", remote, checkout)
            base = git("rev-parse", "HEAD", cwd=checkout).stdout.strip()
            changed = append_catalog(checkout, staging, encoded, report)
            if not changed:
                return expected, False
            git("add", "--", *changed, cwd=checkout)
            identity = []
            for field in ("user.name", "user.email"):
                value = git("config", "--get", field, cwd=PROJECT_ROOT, check=False).stdout.strip()
                if value:
                    identity.extend(("-c", f"{field}={value}"))
            git(*identity, "commit", "-m", "Add videos to C3Video catalog", cwd=checkout)
            commit = git("rev-parse", "HEAD", cwd=checkout).stdout.strip()
            report("Mengunggah katalog dan video ke GitHub Pages…")
            try:
                result = git("push", "origin", f"HEAD:refs/heads/{BRANCH}", cwd=checkout, check=False)
                if result.returncode == 0:
                    return expected, True
                failure = result.stderr.strip() or "GitHub menolak upload."
            except subprocess.TimeoutExpired:
                failure = "Waktu upload habis. Cek katalog publik sebelum mencoba lagi."
            branch = git("ls-remote", "origin", f"refs/heads/{BRANCH}", cwd=checkout, check=False)
            current = branch.stdout.split()
            if current and current[0] == commit:
                return expected, True
            if not current or current[0] == base:
                raise RuntimeError(failure)
            report("Katalog berubah saat upload. Menggabungkan dengan versi terbaru…")
    raise RuntimeError("Katalog masih berubah. Coba terbitkan ulang sebentar lagi.")


def wait_for_pages(expected, stop, *, base=PAGES_URL, timeout=240, interval=8):
    deadline = time.monotonic() + timeout
    headers = {"Cache-Control": "no-cache"}
    while not stop.is_set() and time.monotonic() < deadline:
        try:
            with urlopen(Request(base + "catalog.json", headers=headers), timeout=6) as response:
                raw = response.read(CATALOG_LIMIT + 1)
            if len(raw) <= CATALOG_LIMIT:
                published = {item["url"] for item in json.loads(raw)}
                if published.issuperset(expected):
                    for path in expected:
                        request = Request(base + path.lstrip("/"), headers={**headers, "Range": "bytes=0-6"})
                        with urlopen(request, timeout=6) as response:
                            if response.read(7) != b"C3V1" + bytes((128, 64, FPS)):
                                break
                    else:
                        return True
        except (URLError, OSError, ValueError, TypeError, KeyError):
            pass
        stop.wait(max(0, min(interval, deadline - time.monotonic())))
    return False


class PublisherWindow:
    def __init__(self, root):
        self.root = root
        self.events = queue.Queue()
        self.stop = threading.Event()
        self.busy = False
        self.uploaded = False

        root.title("C3Video Publisher")
        root.geometry("700x460")
        root.minsize(560, 380)
        root.protocol("WM_DELETE_WINDOW", self.close)
        style = ttk.Style(root)
        style.configure("Heading.TLabel", font=("Segoe UI", 19, "bold"))

        panel = ttk.Frame(root, padding=22)
        panel.pack(fill="both", expand=True)
        ttk.Label(panel, text="C3Video Publisher", style="Heading.TLabel").pack(anchor="w")
        ttk.Label(panel, text="Konversi MP4 dan terbitkan ke katalog publik C3OS.").pack(anchor="w", pady=(4, 14))

        controls = ttk.Frame(panel)
        controls.pack(fill="x")
        self.choose = ttk.Button(controls, text="Pilih MP4 & Terbitkan", command=self.choose_files)
        self.choose.pack(side="left")
        ttk.Button(controls, text="Buka halaman video",
                   command=lambda: webbrowser.open(PAGES_URL)).pack(side="right")

        self.status = tk.StringVar(value="Siap. Pilih video yang boleh kamu bagikan secara publik.")
        ttk.Label(panel, textvariable=self.status, wraplength=510).pack(anchor="w", pady=(15, 6))
        self.progress = ttk.Progressbar(panel, mode="indeterminate")
        self.progress.pack(fill="x", pady=(0, 12))
        self.log = tk.Text(panel, height=9, wrap="word", state="disabled", padx=9, pady=7)
        self.log.pack(fill="both", expand=True)
        root.after(100, self.poll)

    def log_line(self, line):
        self.log.configure(state="normal")
        self.log.insert("end", line + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def choose_files(self):
        files = filedialog.askopenfilenames(
            parent=self.root, title="Pilih MP4 untuk diterbitkan ke katalog publik",
            initialdir=DEFAULT_FOLDER if DEFAULT_FOLDER.is_dir() else PROJECT_ROOT,
            filetypes=[("Video MP4", "*.mp4")],
        )
        if files:
            self.stop.clear()
            self.busy = True
            self.uploaded = False
            self.choose.state(["disabled"])
            self.progress.start(12)
            self.status.set("Menyiapkan video…")
            threading.Thread(target=self.run, args=(files,), daemon=True).start()

    def run(self, files):
        try:
            expected, changed = publish(files, lambda message: self.events.put(("progress", message)))
        except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
            self.events.put(("done", f"Gagal: {error}"))
            return
        self.events.put(("uploaded", "Upload selesai. Menunggu GitHub Pages…"
                        if changed else "Video sudah ada di katalog GitHub. Memeriksa Pages…"))
        live = wait_for_pages(expected, self.stop)
        message = ("Video sudah tayang. Buka ulang katalog di C3OS." if live else
                   "Video sudah di gh-pages. GitHub Pages masih memproses atau belum bisa diverifikasi.")
        self.events.put(("done", message))

    def poll(self):
        while True:
            try:
                kind, message = self.events.get_nowait()
            except queue.Empty:
                break
            self.status.set("Upload gagal. Lihat detail di bawah." if message.startswith("Gagal:") else message)
            self.log_line(message)
            if kind == "uploaded":
                self.uploaded = True
            if kind == "done":
                self.busy = False
                self.progress.stop()
                self.choose.state(["!disabled"])
        self.root.after(100, self.poll)

    def close(self):
        if self.busy and not self.uploaded:
            self.status.set("Tunggu sampai konversi dan upload ke GitHub selesai.")
            return
        self.stop.set()
        self.root.destroy()


def main():
    root = tk.Tk()
    PublisherWindow(root)
    root.mainloop()


if __name__ == "__main__":
    main()
