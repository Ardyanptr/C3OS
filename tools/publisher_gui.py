"""C3OS desktop publisher. All release decisions stay in update_publisher."""
import json
import os
import queue
import re
import secrets
import subprocess
import sys
import threading
import webbrowser
from pathlib import Path

import update_publisher as pub


def worker(action, token, value):
    def ask(prompt):
        if prompt.startswith("Judul"):
            return value
        print("\n" + token + prompt, flush=True)
        return input()

    if action == "preview":
        pub.prepare()
    elif action == "diff":
        pub.prepare(detail=True)
    elif action == "publish":
        pub.prepare(publish=True, ask=ask)
    elif action == "resume":
        pub.promote(pub.git("rev-parse", "--verify", pub.PENDING), ask)
    elif action == "usb":
        pub.upload_usb(json.loads(value))
    else:
        raise pub.Stop("Aksi tidak dikenal")


def launch(action, value, events):
    token = secrets.token_hex(24)
    # A fresh interpreter keeps native compiler, Lua and PlatformIO output in order.
    try:
        with subprocess.Popen(
            [sys.executable, "-B", "-u", str(Path(__file__).resolve()),
             "--worker", action, token, value],
            cwd=pub.ROOT, text=True, encoding="utf-8", errors="replace",
            env=dict(os.environ, PYTHONUTF8="1", PYTHONIOENCODING="utf-8",
                     GIT_TERMINAL_PROMPT="0", PYTHONUNBUFFERED="1"),
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ) as child:
            for line in child.stdout:
                if line.startswith(token):
                    events.put(("ask", (line[len(token):].strip(), child)))
                else:
                    events.put(("line", line))
            events.put(("exit", child.wait()))
    except OSError as exc:
        events.put(("line", f"STOP: {exc}\n"))
        events.put(("exit", 1))


NAVY, BG, TEXT, MUTED = "#14243a", "#eff3f8", "#172d46", "#52687f"
BLUE, GREEN, RED = "#205acd", "#04755b", "#b52f45"
ACTIONS = dict(preview="Periksa paket", diff="Lihat diff lengkap",
               publish="Buat kandidat", resume="Lanjutkan kandidat", usb="Upload yang dicentang")


class Publisher:
    def __init__(self, root, *, before_usb=None):
        self.root = root
        self.before_usb = before_usb
        if isinstance(root, tk.Tk):
            root.title("C3OS  /  Update Publisher")
            root.geometry("1080x730")
            root.minsize(860, 710)
            root.protocol("WM_DELETE_WINDOW", self.close)
        root.configure(bg=BG)
        self.events = queue.Queue(maxsize=1200)
        self.controls = []
        self.busy = False
        self.prompt = None
        self.url = None
        self.cancelled = False
        bar = tk.Frame(root, bg=NAVY, padx=22, pady=14)
        bar.pack(fill="x")
        self.label(bar, "C3OS    /    Publisher", 16, "white", True).pack(side="left")
        self.status = self.label(bar, "Siap", 11, "#91efcf", True)
        self.status.pack(side="right")
        side = tk.Frame(root, bg="white", padx=18, pady=14)
        side.pack(side="left", fill="y")
        self.heading(side, "01    Periksa C3OS")
        self.action(side, "preview", True)
        self.action(side, "diff")
        self.heading(side, "02    Rilis GitHub")
        self.label(side, "Judul rilis", 10, MUTED).pack(anchor="w")
        self.title = tk.Entry(side, font=("Segoe UI", 11), width=25, relief="solid", bd=1)
        self.title.pack(fill="x", ipady=5, pady=(4, 0))
        self.controls.append(self.title)
        self.count = self.label(side, "0 / 60 byte", 9, MUTED)
        self.count.pack(anchor="e")
        self.title.bind("<KeyRelease>", self.counter)
        self.action(side, "publish")
        self.action(side, "resume")
        self.heading(side, "USB lokal")
        self.boards = {}
        self.ports = {}
        for k, name in (("1", "ESP32-C3"), ("2", "ESP8266"), ("3", "Pico / BOOTSEL")):
            row = tk.Frame(side, bg="white")
            row.pack(fill="x")
            var = self.boards[k] = tk.BooleanVar()
            box = tk.Checkbutton(row, variable=var, text=name, bg="white", fg=TEXT,
                                 activebackground="white", font=("Segoe UI", 10))
            box.pack(side="left")
            if k != "3":
                port = self.ports[k] = tk.Entry(row, width=8)
                port.pack(side="right")
                self.label(row, "COM", 9, MUTED).pack(side="right", padx=4)
                self.controls.append(port)
            self.controls.append(box)
        self.action(side, "usb", True)

        main = tk.Frame(root, bg=BG, padx=18, pady=14)
        main.pack(fill="both", expand=True)
        self.heading_text = self.label(main, "Mulai dengan periksa paket", 15, TEXT, True)
        self.heading_text.pack(anchor="w")
        self.summary = self.label(main, pub.SLUG + "    /    main", 10, MUTED)
        self.summary.pack(anchor="w", pady=(3, 10))
        self.progress = ttk.Progressbar(main, mode="indeterminate")
        self.progress.pack(fill="x", pady=(0, 8))
        self.approve = tk.Frame(main, bg="#fff1cd", padx=12, pady=10)
        self.question = self.label(self.approve, "", 10, TEXT, True)
        self.question.pack(anchor="w")
        self.answer = tk.Entry(self.approve, width=20, font=("Consolas", 11))
        self.answer.pack(side="left", fill="x", expand=True, ipady=4, pady=(7, 0))
        for name, accept in (("Konfirmasi", True), ("Batal", False)):
            self.button(self.approve, name, lambda ok=accept: self.reply(ok), accept).pack(
                side="right", padx=(7, 0), pady=(7, 0))
        footer = tk.Frame(main, bg=BG)
        footer.pack(side="bottom", fill="x", pady=(8, 0))
        self.button(footer, "Salin log", self.copy).pack(side="right")
        self.link = self.button(footer, "Buka GitHub", lambda: webbrowser.open(self.url))
        self.link.pack(side="right", padx=6)
        self.link.configure(state="disabled")
        self.label(footer, "!  File boot penting", 9, MUTED, True).pack(side="left")
        self.log = ScrolledText(main, bg="white", fg=TEXT, relief="flat", padx=12, pady=12,
                                wrap="char", font=("Consolas", 10), state="disabled")
        self.log.pack(fill="both", expand=True)
        for tag, color in (("plus", GREEN), ("minus", RED), ("info", BLUE), ("warn", "#a65505")):
            self.log.tag_configure(tag, foreground=color)
        self.write("1  Periksa file dan jalankan simulasi boot tanpa push.\n\n"
                   "2  Tinjau diff, lalu isi judul untuk membuat kandidat.\n"
                   "   GitHub Actions harus lulus sebelum rilis ke main.\n\n"
                   "3  Jika koneksi terputus, lanjutkan kandidat tersimpan.\n\n"
                   "USB lokal\nCentang board lalu klik Upload yang dicentang.\n"
                   "Kosongkan port untuk deteksi otomatis atau isi nomor COM.\n"
                   "Sambungkan Pico dalam mode BOOTSEL sebelum upload.\n")
        root.after(50, self.poll)

    @staticmethod
    def label(parent, text, size, color, bold=False):
        return tk.Label(parent, text=text, bg=parent["bg"], fg=color, anchor="w",
                        font=("Segoe UI", size, "bold" if bold else "normal"))

    def heading(self, parent, text):
        self.label(parent, text, 11, TEXT, True).pack(anchor="w", pady=(10, 5))

    @staticmethod
    def button(parent, name, command, primary=False):
        return tk.Button(parent, text=name, command=command, relief="flat", cursor="hand2",
                         bg=BLUE if primary else "#e5edf9", fg="white" if primary else TEXT,
                         activebackground="#c1d7ff", font=("Segoe UI", 10, "bold"),
                         padx=10, pady=5, bd=0)

    def action(self, parent, key, primary=False):
        btn = self.button(parent, ACTIONS[key], lambda: self.start(key), primary)
        btn.pack(fill="x", pady=3)
        self.controls.append(btn)

    def counter(self, event=None):
        n = len(self.title.get().strip().encode())
        self.count.configure(text=f"{n} / 60 byte", fg=RED if n > 60 else MUTED)

    def start(self, action):
        if self.busy:
            return
        value = ""
        if action == "publish":
            value = self.title.get().strip()
            if not value.isprintable() or not 0 < len(value.encode()) <= 60:
                return messagebox.showwarning("Judul rilis", "Isi judul rilis sepanjang 1-60 byte.")
        if action == "resume" and not messagebox.askokcancel(
                "Lanjutkan kandidat", "Kirim ulang kandidat tersimpan ke GitHub dan cek CI?\n"
                "Rilis ke main tetap perlu konfirmasi."):
            return
        if action == "usb":
            selected = {k: self.ports[k].get().strip() if k in self.ports else ""
                        for k, v in self.boards.items() if v.get()}
            value = json.dumps(selected)
            if not selected:
                return messagebox.showwarning("USB", "Pilih minimal satu board.")
            if self.before_usb and not self.before_usb():
                return
        self.busy = True
        self.cancelled = False
        self.url = None
        self.link.configure(state="disabled")
        for c in self.controls:
            c.configure(state="disabled")
        self.heading_text.configure(text=ACTIONS[action])
        self.summary.configure(text="Mengunggah firmware USB..." if action == "usb" else "Memeriksa sumber lokal...")
        self.status.configure(text="Berjalan", fg="#bcd8ff")
        self.progress.start(12)
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        threading.Thread(target=launch, args=(action, value, self.events), daemon=True).start()

    def write(self, line):
        tag = ""
        if line.startswith(("+", "OK", "[INIT/OK]", "CI lulus", "Rilis selesai")):
            tag = "plus"
        elif line.startswith(("-", "STOP:", "DI LUAR")):
            tag = "minus"
        elif line.startswith("!"):
            tag = "warn"
        elif line.startswith(("diff ", "@@", "Baseline ", "Kandidat ", "https://")):
            tag = "info"
        if line.startswith(("Baseline ", "Menunggu GitHub", "CI lulus", "Ikuti instruksi")) or (
                " -> " in line and "| manifest " in line):
            self.summary.configure(text=line.strip()[:85])
        url = re.search(r"https://github\.com/Ardyanptr/C3OS/(?:compare/|actions/runs/)[\w./-]+", line)
        if url:
            self.url = url.group()
            self.link.configure(state="normal")
        follow = self.log.yview()[1] >= .99
        self.log.configure(state="normal")
        self.log.insert("end", line, tag)
        self.log.configure(state="disabled")
        if follow:
            self.log.see("end")

    def reply(self, accept):
        if not self.prompt:
            return
        question, child = self.prompt
        value = self.answer.get().strip()
        if accept and not question.startswith("Ketik " + value + " untuk "):
            return messagebox.showwarning("Konfirmasi", "Ketik frasa sesuai petunjuk.")
        self.cancelled = not accept
        self.approve.pack_forget()
        self.prompt = None
        self.status.configure(text="Berjalan", fg="#bcd8ff")
        self.progress.start(12)
        try:
            child.stdin.write((value if accept else "") + "\n")
            child.stdin.flush()
        except OSError:
            self.write("STOP: Proses sudah berhenti.\n")

    def poll(self):
        for _ in range(100):
            try:
                kind, data = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "line":
                self.write(data)
            elif kind == "ask":
                self.prompt = data
                self.progress.stop()
                self.status.configure(text="Perlu konfirmasi", fg="#ffda88")
                self.question.configure(text=data[0])
                self.answer.delete(0, "end")
                self.approve.pack(side="bottom", fill="x", pady=(8, 0), before=self.log)
                self.answer.focus_set()
            else:
                self.busy = False
                self.prompt = None
                self.approve.pack_forget()
                self.progress.stop()
                for c in self.controls:
                    c.configure(state="normal")
                status = "Gagal" if data else "Dibatalkan" if self.cancelled else "Selesai"
                self.status.configure(text=status, fg="#ffb3b3" if data else "#91efcf")
                if not data and self.heading_text.cget("text") == ACTIONS["usb"]:
                    self.summary.configure(text="Upload USB selesai.")
                if data or self.cancelled:
                    self.summary.configure(text="Periksa log di bawah." if data else "Operasi dibatalkan.")
                    self.log.see("end")
        self.root.after(50, self.poll)

    def copy(self):
        self.root.clipboard_clear()
        self.root.clipboard_append(self.log.get("1.0", "end-1c"))

    def close(self):
        if self.busy:
            return messagebox.showinfo("Publisher aktif", "Tunggu proses selesai atau pilih Batal saat konfirmasi.")
        self.root.destroy()


if __name__ == "__main__" and sys.argv[1:2] == ["--worker"]:
    try:
        worker(*sys.argv[2:])
    except Exception as exc:
        print(f"STOP: {exc}", file=sys.stderr)
        sys.exit(1)
else:
    import tkinter as tk
    from tkinter import messagebox, ttk
    from tkinter.scrolledtext import ScrolledText

    if __name__ == "__main__":
        root = tk.Tk()
        Publisher(root)
        root.mainloop()

