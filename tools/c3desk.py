"""C3 Desk - USB companion for C3OS."""
if __package__:
    from .desk_tasks import TaskManager
else:
    from desk_tasks import TaskManager
import base64
import zlib
import sys
import time
import tkinter as tk
from pathlib import Path
from tkinter import ttk, filedialog, simpledialog, messagebox
from tkinter.scrolledtext import ScrolledText

sys.path.append(str(Path.home() / ".platformio/penv/Lib/site-packages"))
import serial
from serial.tools import list_ports


# HWCDC defaults to 256 RX bytes. Leave room for the header, offset and LF.
UPLOAD_BLOCK = 144


def pixels(data):
    raw = base64.b64decode(data, validate=True)
    if len(raw) != 1024:
        raise ValueError("Invalid OLED frame")
    return b"P6\n128 64\n255\n" + b"".join(
        b"\x77\xff\xdb" if byte & (1 << bit) else b"\x09\x15\x22"
        for page in range(0, 1024, 128)
        for bit in range(8) for byte in raw[page:page+128])


class DeskPanel:
    def setup(self, can_connect=None):
        self.can_connect = can_connect
        self.configure(bg="#101d2b")
        self.version = 0
        self.boot_console = False
        self.next_hello = self.list_deadline = self.data_deadline = 0
        self.attempts = 0
        self.upload = None
        self.rc_busy = self.rc_output = False
        self.usb = None
        self.ready = False
        self.buf = b""
        self.listing = 0
        self.path = "/"
        self.last = None
        self.next_frame = self.next_links = 0
        style = ttk.Style()
        style.theme_use("clam")
        panel, surface, accent = "#152639", "#21374c", "#70e5c1"
        style.configure(".", font=("Segoe UI", 10), background=panel, foreground="#e4edf6",
                        borderwidth=0, darkcolor=panel, lightcolor=panel, bordercolor=panel)
        style.configure("TLabel", padding=6, foreground="#bad0df")
        style.configure("TButton", padding=(14, 9), background=surface, relief="flat")
        style.map("TButton", background=[("active", "#31516a")])
        style.configure("Accent.TButton", background=accent, foreground="#092838", font=("Segoe UI", 10, "bold"))
        style.map("Accent.TButton", background=[("active", "#9bf4d7")])
        style.configure("TNotebook", background="#101d2b", tabmargins=(0, 0, 0, 10))
        style.configure("TNotebook.Tab", background="#101d2b", foreground="#a6bdce", padding=(12, 11))
        style.map("TNotebook.Tab", background=[("selected", panel)], foreground=[("selected", accent)])
        style.configure("TEntry", fieldbackground="#091522", insertcolor=accent, padding=9)
        style.configure("TCombobox", padding=7, arrowcolor=accent)
        style.map("TCombobox", fieldbackground=[("readonly", surface)], foreground=[("readonly", "white")])
        style.configure("Treeview", fieldbackground="#102032", background="#102032", rowheight=33)
        style.configure("Treeview.Heading", background=surface, padding=8)
        style.map("Treeview", background=[("selected", "#285365")])
        style.configure("Horizontal.TProgressbar", background=accent, troughcolor=surface)
        self.option_add("*Text.background", "#091522")
        self.option_add("*Text.foreground", "#c0efea")
        self.option_add("*Text.relief", "flat")
        self.option_add("*Text.padX", 12)
        self.option_add("*Text.padY", 10)
        top = tk.Frame(self, bg="#101d2b")
        top.pack(fill="x", padx=18, pady=12)
        tk.Label(top, text="C3  /  DESK", font=("Segoe UI", 17, "bold"),
                 bg="#101d2b", fg="#77ffdb").pack(side="left")
        self.port = ttk.Combobox(top, width=10, state="readonly", postcommand=self.scan)
        self.port.pack(side="left", padx=16)
        self.scan()
        self.connect = ttk.Button(top, text="Hubungkan", style="Accent.TButton", command=self.toggle)
        self.connect.pack(side="left")
        self.status = tk.StringVar(value="USB serial  ·  115200")
        tk.Label(top, textvariable=self.status, bg="#101d2b", fg="white",
                 wraplength=330).pack(side="right")
        self.tabs = ttk.Notebook(self)
        self.tabs.pack(fill="both", expand=True, padx=18, pady=(0, 18))
        screen, files, console, links, rc = [ttk.Frame(self.tabs, padding=16) for _ in range(5)]
        for tab, name in zip((screen, files, console, links, rc),
                             ("OLED", "LittleFS", "Serial Monitor", "Antarboard", "RCPM")):
            self.tabs.add(tab, text=name)
        self.tasks = TaskManager(self.tabs, self.send)
        self.tabs.add(self.tasks, text="Task Manager")
        self.screen = tk.Label(screen, bg="#091522", fg="#77ffdb",
                               font=("Consolas", 14), text="Menunggu layar C3OS")
        self.screen.pack(expand=True, fill="both", padx=16, pady=12)
        keys = ttk.Frame(screen)
        keys.pack()
        for i, name in enumerate(("↑  Atas", "↓  Bawah", "OK", "Action")):
            tk.Button(keys, text=name, command=lambda k=i: self.key(k),
                      repeatdelay=100, repeatinterval=85, font=("Segoe UI", 10),
                      width=12, bg=surface, fg=accent, activebackground=accent, relief="flat", pady=6).pack(side="left", padx=4)
        ttk.Label(screen, text="↑  ↓   Enter   Esc    ·    Action bisa mematikan perangkat di menu Power").pack()
        ttk.Button(screen, text="Kirim teks ke keyboard", command=self.send_keyboard_text).pack()
        bar = ttk.Frame(files)
        bar.pack(fill="x")
        ttk.Button(bar, text="Naik", command=lambda: self.ls(self.path.rpartition("/")[0] or "/")).pack(side="left")
        ttk.Button(bar, text="Muat ulang", command=lambda: self.ls(self.path)).pack(side="left")
        self.folder = ttk.Label(bar, text="Belum terhubung")
        ttk.Button(bar, text="Upload file", style="Accent.TButton", command=self.pick).pack(side="right")
        self.folder.pack(side="left", fill="x", expand=True)
        footer = ttk.Frame(files)
        footer.pack(side="bottom", fill="x", pady=(12, 0))
        self.note = ttk.Label(footer, text="Klik dua kali untuk membuka folder", width=42)
        self.note.pack(side="left")
        self.progress = ttk.Progressbar(footer)
        self.progress.pack(side="left", fill="x", expand=True, padx=12)
        self.cancel = ttk.Button(footer, text="Batal", command=self.cancel_upload, state="disabled")
        self.cancel.pack(side="right")
        self.tree = ttk.Treeview(files, columns=("kind", "size"))
        for col, name in zip(("#0", "kind", "size"), ("Nama", "Jenis", "Byte")):
            self.tree.heading(col, text=name)
        scroll = ttk.Scrollbar(files, command=self.tree.yview)
        scroll.pack(side="right", fill="y", pady=(12, 0))
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.column("#0", width=360)
        self.tree.column("kind", width=145)
        self.tree.column("size", width=135, anchor="e")
        self.tree.pack(fill="both", expand=True, pady=(12, 0))
        self.tree.bind("<Double-1>", self.enter)
        self.log = ScrolledText(console, bg="#091522", fg="#c0efea", font=("Consolas", 10),
                                height=10, state="disabled")
        self.log.pack(fill="both", expand=True)
        self.entry = ttk.Entry(console)
        self.entry.pack(fill="x", side="left", expand=True)
        self.entry.bind("<Return>", self.submit)
        ttk.Button(console, text="Kirim", command=self.submit).pack(side="right")
        self.colors = ("#70e5c1", "#ffbd78")
        self.series = []
        self.cards = []
        header = ttk.Frame(links)
        header.pack(fill="x")
        for color in self.colors:
            card = ttk.Label(header, foreground=color, font=("Segoe UI", 11, "bold"))
            card.pack(side="left", expand=True, fill="x")
            self.cards.append(card)
        self.chart = tk.Canvas(links, bg="#091522", highlightthickness=0, height=150)
        self.chart.pack(fill="both", expand=True, pady=(6, 0))
        self.chart.bind("<Configure>", lambda event: self.draw_rates())
        ttk.Label(links, text="60 detik terakhir   ·   req/s dari TX ESP32-C3   ·   UART sendCommand dan tulis I²C C3EC yang berhasil").pack(anchor="w")
        self.reset_rates()
        shortcuts = ttk.Frame(rc)
        shortcuts.pack(fill="x", pady=(0, 12))
        ttk.Label(shortcuts, text="Sesi tanpa reboot").pack(side="left")
        for name in ("help", "hwinfo", "mem info", "fs info", "dir"):
            ttk.Button(shortcuts, text=name, width=7, command=lambda c=name: self.run_rc(c)).pack(side="left", padx=3)
        self.terminal = ScrolledText(rc, font=("Consolas", 11), height=9, state="disabled")
        self.terminal.pack(fill="both", expand=True)
        self.append(self.terminal, "Ketik help untuk melihat perintah yang tersedia. Gunakan exit untuk mereset sesi.")
        self.command = ttk.Entry(rc, font=("Consolas", 11))
        self.command.pack(side="left", fill="x", expand=True, pady=(12, 0))
        self.command.bind("<Return>", lambda e: self.run_rc(self.command.get()))
        ttk.Button(rc, text="Jalankan", style="Accent.TButton",
                   command=lambda: self.run_rc(self.command.get())).pack(side="right", pady=(12, 0))
        self.winfo_toplevel().bind("<KeyPress>", self.keyboard, add="+")
        self.tabs.bind("<<NotebookTabChanged>>", self.changed)
        self.activity = ScrolledText(links, height=4, font=("Consolas", 10), state="disabled")
        self.activity.pack(fill="x")
        self.previous = None
        self.after(25, self.poll)

    def run_rc(self, line):
        line = line.strip()
        if not self.ready or self.version < 2:
            return self.append(self.terminal, "Hubungkan C3OS dengan firmware Desk v2.")
        if self.upload or self.rc_busy:
            return self.append(self.terminal, "Tunggu operasi sebelumnya selesai.")
        if not line or len(line.encode()) >= 256 or not line.isprintable():
            return self.append(self.terminal, "Masukkan satu baris, maksimal 255 byte.")
        self.command.delete(0, "end")
        self.command.focus_set()
        self.append(self.terminal, "> " + line)
        self.rc_busy = True
        self.deadline = time.monotonic() + 15
        self.send("@D RC " + line)

    def pick(self):
        if not self.ready or self.version < 2:
            return self.note.configure(text="Hubungkan C3OS dengan firmware Desk v2.")
        if self.listing or self.upload or self.rc_busy:
            return self.note.configure(text="Tunggu operasi sebelumnya selesai.")
        name = filedialog.askopenfilename(title="Upload ke " + self.path, filetypes=[("Semua file", "*")])
        if name and self.ready:
            self.start_upload(Path(name))

    def start_upload(self, source):
        dest = self.path.rstrip("/") + "/" + source.name
        if not dest.isprintable() or len(dest.encode()) > 180:
            return self.note.configure(text="Nama terlalu panjang atau tidak valid.")
        try:
            self.total = source.stat().st_size
            if self.total > 0xffffffff:
                return self.note.configure(text="File terlalu besar.")
            self.upload = source.open("rb")
        except OSError as exc:
            return self.note.configure(text=str(exc))
        self.offset = self.crc = 0
        self.acked = -1
        self.destination = dest
        self.verifying = False
        self.deadline = time.monotonic() + 10
        self.progress.configure(value=0)
        self.cancel.configure(state="normal")
        self.note.configure(text="Mengirim " + source.name)
        self.send(f"@D PUT START {self.total} {dest}")

    def chunk(self, ack):
        if not self.upload:
            return
        if ack == self.acked:
            return  # Duplicate ACK, including the final one during CRC verification.
        if ack < 0 or ack > self.offset or ack < self.acked or self.verifying:
            return self.upload_error("E_ACK", f"ACK {ack}, target {self.offset}")
        if ack < self.offset:
            # A short write can leave a valid Base64 prefix on the board.
            # Resume at the confirmed byte. The final CRC covers the original file.
            self.append(self.log, f"[PUT W_SHORT] ACK {ack}/{self.offset}, lanjut dari {ack}")
            self.pending = self.pending[ack-self.acked:]
            self.acked = ack
            self.deadline = time.monotonic() + 12
            self.send(f"@D PUT DATA {ack} " + base64.b64encode(self.pending).decode())
            return
        self.acked = ack
        try:
            data = self.upload.read(UPLOAD_BLOCK)
        except OSError as exc:
            return self.upload_error("E_READ", str(exc))
        if self.offset + len(data) > self.total or (not data and ack != self.total):
            return self.upload_error("E_SIZE", "Ukuran file sumber berubah")
        self.pending = data
        self.deadline = time.monotonic() + 12
        self.progress.configure(value=100 * ack / max(self.total, 1))
        if data:
            self.offset += len(data)
            self.crc = zlib.crc32(data, self.crc)
            self.note.configure(text=f"{ack:,} / {self.total:,} byte")
            self.send(f"@D PUT DATA {ack} " + base64.b64encode(data).decode())
        else:
            self.verifying = True
            self.cancel.configure(state="disabled")
            self.note.configure(text="Memeriksa CRC32…")
            self.send(f"@D PUT END {self.crc:08x}")

    def upload_error(self, code, reason, cancel=True):
        if self.upload:
            self.finish(f"{code} · {reason}")
            if cancel:
                self.send("@D PUT CANCEL")

    def finish(self, message):
        if self.upload:
            self.append(self.log, f"[PUT] {self.destination} ({max(0,self.acked)}/{self.total} byte) {message}")
            self.upload.close()
            self.upload = None
            self.note.configure(text=message)
            self.cancel.configure(state="disabled")

    def cancel_upload(self):
        if self.upload:
            self.finish("Transfer dibatalkan")
            self.send("@D PUT CANCEL")

    def scan(self):
        ports = [p.device for p in list_ports.comports()]
        self.port["values"] = ports
        if self.port.get() not in ports:
            self.port.set(ports[0] if ports else "")

    def close_port(self, reason):
        self.tasks.reset()
        self.finish(f"E_USB · {reason}")
        self.rc_busy = self.rc_output = False
        if self.usb:
            self.usb.close()
        self.usb = None
        self.ready = False
        self.buf = b""
        self.last = None
        self.port.configure(state="readonly")
        self.connect.configure(text="Hubungkan")
        self.status.set(reason)
        self.screen.configure(image="", text="Menunggu layar C3OS")
        self.reset_rates()
        self.tree.delete(*self.tree.get_children())
        self.listing = 0
        self.path = "/"
        self.folder.configure(text="Belum terhubung")

    def toggle(self):
        if self.usb:
            self.close_port("Terputus")
        elif self.port.get():
            if self.can_connect and not self.can_connect():
                self.status.set("Tunggu Publisher selesai")
                return
            try:
                # Keep the ESP32-C3 USB serial/JTAG reset lines inactive on open.
                port = serial.Serial(None, 115200, timeout=0, write_timeout=.5)
                port.port = self.port.get()
                port.dtr = port.rts = False
                port.open()
                self.usb = port
                self.port.configure(state="disabled")
                self.connect.configure(text="Putuskan")
                self.wait_for_device("Port terbuka", .3)
            except OSError as exc:
                self.close_port(str(exc))
        else:
            self.scan()
            self.status.set("Pilih port USB")

    def wait_for_device(self, reason, delay=0):
        self.tasks.reset()
        self.ready = False
        self.boot_console = False
        self.version = self.listing = self.attempts = 0
        self.last = None
        self.data_deadline = 0
        self.next_hello = time.monotonic() + delay
        self.status.set(f"{self.port.get()} · {reason}")
        self.folder.configure(text="Menunggu respons C3OS")
        self.screen.configure(image="", text="Menunggu respons C3OS")
        self.tree.delete(*self.tree.get_children())
        self.reset_rates()

    def hello(self):
        if self.usb and not self.ready and not self.boot_console:
            self.attempts += 1
            self.next_hello = time.monotonic() + (1.25 if self.attempts < 5 else 5)
            if self.attempts >= 4:
                self.status.set(f"{self.port.get()} · C3OS belum menjawab · mencoba ulang")
                self.folder.configure(text="E_HELLO · C3OS belum menjawab")
                self.screen.configure(text="E_HELLO  ·  C3OS belum menjawab")
            else:
                self.status.set(f"{self.port.get()} · Menghubungi C3OS ({self.attempts})")
            self.send("@D HELLO")

    def service_device(self, now):
        if not self.ready:
            if now >= self.next_hello:
                self.hello()
            return
        if self.listing:
            if now >= self.list_deadline:
                self.append(self.log, f"[E_LS] {self.path} · respons LittleFS terputus")
                self.wait_for_device("E_LS · memulihkan koneksi")
            return
        tab = self.tabs.index("current")
        if tab == 5:
            self.tasks.poll(now)
            return
        if tab not in (0, 3):
            self.data_deadline = 0
            return
        if self.data_deadline and now >= self.data_deadline:
            self.wait_for_device("E_DATA · memulihkan koneksi")
            return
        if not self.data_deadline:
            self.data_deadline = now + 5
        if tab == 0 and now >= self.next_frame:
            self.send("@D FRAME")
            self.next_frame = now + .15
        elif tab == 3 and now >= self.next_links:
            self.send("@D LINKS")
            self.next_links = now + 1

    def send(self, line):
        if self.usb:
            try:
                self.usb.write((line + "\n").encode())
            except OSError as exc:
                self.close_port(str(exc))

    def submit(self, event=None):
        if self.usb and not self.upload and not self.rc_busy and self.entry.get():
            self.send(self.entry.get())
            self.entry.delete(0, "end")

    def send_keyboard_text(self):
        if not self.ready or self.upload or self.rc_busy:
            self.status.set("Hubungkan C3OS dan tunggu operasi USB selesai")
            return
        value = simpledialog.askstring("Kirim teks", "Buka keyboard C3OS, lalu isi teks (maks. 96 karakter).",
                                       parent=self.winfo_toplevel())
        if not value:
            return
        if len(value) > 96 or any(not 32 <= ord(c) <= 126 for c in value):
            messagebox.showwarning("Kirim teks", "Gunakan 1–96 karakter ASCII.", parent=self.winfo_toplevel())
            return
        self.send("@D TEXT " + base64.b64encode(value.encode("ascii")).decode("ascii"))

    def keyboard(self, event):
        if not self.winfo_ismapped() or not str(event.widget).startswith(str(self)):
            return
        if self.tabs.index("current") == 0 and event.widget != self.port:
            k = {"Up": 0, "Down": 1, "Return": 2, "Escape": 3}.get(event.keysym)
            if k is not None:
                self.key(k)
                return "break"

    def key(self, k):
        if self.ready and not self.upload:
            self.send(f"@D KEY {k}")

    def reset_rates(self):
        self.previous = None
        self.series.clear()
        self.next_links = 0
        self.show_rates(None, None)
        self.draw_rates()

    def show_rates(self, totals, rates):
        for i, board in enumerate(("ESP8266", "RP2040")):
            speed = "—" if rates is None else f"{rates[i]:.1f}"
            counts = "Menunggu data" if totals is None else f"TX {totals[i*2]:,}    RX {totals[i*2+1]:,}"
            self.cards[i].configure(text=f"{board}     {speed} req/s\n{counts}")

    def sample_links(self, totals, now):
        if len(totals) != 4 or min(totals) < 0:
            return
        rates = None
        if self.previous is not None:
            stamp, old = self.previous
            dt = now - stamp
            delta = [n - m for n, m in zip(totals, old)]
            if min(delta) < 0:
                self.reset_rates()
            else:
                for name, count in zip(("C3 → ESP8266", "ESP8266 → C3", "C3 → RP2040", "RP2040 → C3"), delta):
                    if count:
                        self.append(self.activity, f"{name:16} +{count}")
                if 0.25 <= dt <= 3:
                    rates = (delta[0] / dt, delta[2] / dt)
        self.previous = now, totals
        self.series = [(t, r) for t, r in self.series if t > now - 60]
        self.series.append((now, rates))
        self.show_rates(totals, rates)
        self.draw_rates()

    def draw_rates(self):
        c = self.chart
        c.delete("all")
        right, bottom = c.winfo_width() - 32, c.winfo_height() - 28
        if right < 120 or bottom < 50:
            return
        left, top = 58, 18
        peak = max((max(r) for _, r in self.series if r), default=0)
        step = 1
        while 4 * step < peak:
            step *= 2
        ink = "#98afc4"
        for i in range(5):
            y = bottom - (bottom - top) * i / 4
            c.create_line(left, y, right, y, fill="#203548")
            c.create_text(left-9, y, anchor="e", text=str(i*step), fill=ink)
            x = left + (right - left) * i / 4
            c.create_text(x, bottom+15, text=f"−{60-i*15}s" if i < 4 else "0s", fill=ink)
        if not self.series or self.series[-1][1] is None:
            c.create_text((left+right)/2, (top+bottom)/2, text="Menunggu dua sampel", fill=ink)
            return
        for i, color in enumerate(self.colors):
            last = None
            for stamp, rates in self.series:
                if rates is None:
                    last = None
                    continue
                x = right - (self.series[-1][0] - stamp) * (right-left) / 60
                y = bottom - rates[i] * (bottom-top) / (4*step)
                if last:
                    c.create_line(*last, x, y, width=2, fill=color, dash=(6, 4) if i else ())
                last = x, y
            if last:
                radius = 3 if i else 5
                c.create_oval(x-radius, y-radius, x+radius, y+radius, outline="", fill=color)

    def changed(self, event=None):
        self.tasks.next_query = 0
        self.data_deadline = 0
        if self.tabs.index("current") == 3:
            self.previous = None
            self.next_links = 0
        if self.tabs.index("current") == 4:
            self.command.focus_set()
        if self.ready and self.tabs.index("current") == 1:
            self.ls(self.path)

    def ls(self, path):
        if not self.ready:
            if self.usb:
                self.hello()
            return
        if not self.upload and not self.rc_busy and not self.listing:
            self.listing = 1
            self.list_deadline = time.monotonic() + 4
            self.data_deadline = 0
            self.path = path
            self.folder.configure(text=path + " …")
            self.tree.delete(*self.tree.get_children())
            self.send("@D LS " + path)

    def enter(self, event):
        item = self.tree.identify_row(event.y)
        if item and self.tree.set(item, "kind") == "Folder":
            self.ls(self.path.rstrip("/") + "/" + self.tree.item(item, "text"))

    def receive(self, line):
        if line in ("@D TEXT OK", "@D TEXT REJECT"):
            self.status.set("Teks masuk antrean keyboard" if line.endswith(" OK")
                            else "Buka keyboard biasa di C3OS dan coba lagi")
            return
        # A boot log may have ended without LF when the port was opened.
        if not self.ready and not line.startswith("@D "):
            mark = line.rfind("@D ")
            if mark > 0 and line[mark:] in ("@D OK 1", "@D OK 2", "@D READY"):
                self.append(self.log, line[:mark])
                line = line[mark:]
        if not self.ready and (line.startswith("RCPM 115200") or
                               (line.startswith("[") and "ERROR" in line and "unknown command; try help" in line)):
            self.boot_console = True
            self.status.set("RCPM boot · gunakan Serial Monitor")
            self.folder.configure(text="LittleFS Desk tersedia setelah boot normal")
            self.screen.configure(image="", text="RCPM boot · gunakan Serial Monitor")
        if line in ("Boot start", "@D READY"):
            self.reset_rates()
            self.finish("E_RESET · Perangkat restart")
            self.rc_busy = self.rc_output = False
        if line == "@D RC BEGIN":
            self.rc_output = True
        elif line == "@D RC END":
            self.rc_busy = self.rc_output = False
        elif self.rc_output:
            self.deadline = time.monotonic() + 15
            if line.startswith("\x1b[2J"):
                self.terminal.configure(state="normal")
                self.terminal.delete("1.0", "end")
                self.terminal.configure(state="disabled")
            elif line:
                self.append(self.terminal, line)
        elif line.startswith("@D TM ") and self.ready:
            self.tasks.receive(line[6:])
        elif line.startswith("@D PUT ACK "):
            value = line[11:]
            if value.isascii() and value.isdecimal() and len(value) <= 10:
                self.chunk(int(value))
            else:
                self.upload_error("E_FORMAT", "ACK rusak")
        elif line.startswith("@D PUT ERR "):
            self.upload_error("E_DEVICE", line[11:], cancel=False)
        elif line == "@D PUT DONE" and self.upload and self.verifying:
            self.finish("Upload selesai · CRC32 cocok")
            self.progress.configure(value=100)
            self.ls(self.path)
        elif line == "@D READY":
            self.wait_for_device("C3OS siap")
            self.hello()
        elif line in ("@D OK 1", "@D OK 2"):
            if self.ready and self.version == int(line[-1]):
                return
            self.boot_console = False
            self.version = int(line[-1])
            self.ready = True
            self.status.set(f"{self.port.get()} · C3OS terhubung · v{self.version}")
            self.folder.configure(text=self.path)
            if self.tabs.index("current") == 0:
                self.screen.focus_set()
            self.changed()
        elif line.startswith("@D F "):
            if not self.ready:
                return
            if self.last != line:
                self.photo = tk.PhotoImage(data=pixels(line[5:]), format="PPM").zoom(4, 4)
                self.screen.configure(image=self.photo)
                self.last = line
            self.data_deadline = 0
        elif line.startswith("@D I "):
            if self.listing != 1:
                return
            self.list_deadline = time.monotonic() + 4
            kind, size, name = line[5:].split(" ", 2)
            self.tree.insert("", "end", text=name, values=("Folder", "") if kind=="D" else ("File", size))
        elif line == "@D END" and self.listing:
            self.listing = 0
            count = len(self.tree.get_children())
            summary = f"{count} item" if count else "Folder kosong"
            self.folder.configure(text=f"{self.path}  ·  {summary}")
        elif line.startswith("@D ERR") and self.listing:
            self.listing = 0
            self.folder.configure(text=self.path + "  ·  Gagal dibuka")
        elif line.startswith("@D L "):
            self.data_deadline = 0
            self.sample_links(tuple(map(int, line[5:].split())), time.monotonic())
        else:
            if line.startswith(("[C3EC", "[C3VM", "<< FROM ESP8266:", ">> Sent")):
                self.append(self.activity, line)
            self.log.configure(state="normal")
            self.log.insert("end", line + "\n")
            self.log.delete("1.0", "end-1500lines")
            self.log.see("end")
            self.log.configure(state="disabled")
            if line == "Boot start":
                self.wait_for_device("Boot C3OS", 2)

    @staticmethod
    def append(widget, line):
        widget.configure(state="normal")
        widget.insert("end", time.strftime("%H:%M:%S  ") + line + "\n")
        widget.delete("1.0", "end-500lines")
        widget.see("end")
        widget.configure(state="disabled")

    def poll(self):
        try:
            if self.usb:
                self.buf += self.usb.read(16384)
                while b"\n" in self.buf:
                    raw, self.buf = self.buf.split(b"\n", 1)
                    try:
                        self.receive(raw.rstrip(b"\r").decode(errors="replace"))
                    except ValueError:
                        continue
                self.buf = self.buf[-32768:]
                now = time.monotonic()
                if (self.upload or self.rc_busy) and now > self.deadline:
                    if self.upload:
                        stage = "CRC32" if self.verifying else f"ACK {self.offset}"
                        self.upload_error("E_TIMEOUT", f"Menunggu {stage}")
                    else:
                        self.rc_busy = self.rc_output = False
                        self.append(self.terminal, "Waktu tunggu habis")
                if self.upload or self.rc_busy:
                    self.data_deadline = 0
                    self.after(10, self.poll)
                    return
                if self.usb:
                    self.service_device(now)
        except OSError as exc:
            self.close_port(str(exc))
        self.after(25, self.poll)


class Desk(DeskPanel, tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("C3 Desk   /   C3OS")
        self.geometry("940x640")
        self.minsize(810, 570)
        self.setup()


class DeskTab(DeskPanel, tk.Frame):
    def __init__(self, parent, can_connect):
        super().__init__(parent)
        self.setup(can_connect)


if __name__ == "__main__":
    Desk().mainloop()
