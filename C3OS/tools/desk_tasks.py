"""Task Manager view and framed USB snapshots for C3 Desk."""
from dataclasses import dataclass
import time
import tkinter as tk
from tkinter import ttk, messagebox


def duration(seconds):
    hours, rest = divmod(int(seconds), 3600)
    return f"{hours:02}:{rest//60:02}:{rest%60:02}"


def percent(value):
    return "—" if value < 0 else f"{value/10:.1f}%"


@dataclass
class Task:
    ident: str
    start: int
    age: int
    cpu: int
    memory: int
    can_stop: bool
    state: str
    name: str
    location: str
    work: int = 0
    force: bool = False

    @property
    def stop_label(self):
        if self.force:
            return "Tutup paksa"
        if self.can_stop:
            return "Tersedia"
        if self.state == "Stopping":
            return "Sedang berhenti"
        if self.ident.startswith("T"):
            return "Task internal atau tidak dikelola C3OS"
        return "Firmware belum menyediakan End Task"

    @property
    def warning(self):
        if self.force:
            return "Aplikasi akan ditutup paksa. Data yang belum disimpan bisa hilang dan perangkat mungkin perlu direstart."
        if self.ident.startswith("T"):
            return "Fungsi background ini bisa berhenti sampai perangkat direstart."
        return "Perubahan yang belum disimpan bisa hilang."

    @property
    def kind(self):
        if self.ident.startswith("T") and self.can_stop:
            return "Layanan / worker"
        return {"A": "Aplikasi", "P": "Prism", "T": "FreeRTOS"}[self.ident[0]]

    @property
    def key(self):
        return f"{self.ident}:{self.start}"

    @classmethod
    def parse(cls, line):
        ident, start, age, cpu, memory, stop, state, text = line.split(" ", 7)
        if not ident or ident[0] not in "APT":
            raise ValueError("Bad task ID")
        if ident.startswith("P"):
            name, location, work = text.split("\t")
        else:
            name, _, path = text.partition("\t")
            work = 0
            location = ("Firmware C3OS" if ident.startswith("A") else "FreeRTOS") + " / " + name
            if path:
                location = path
                name = path.rsplit("/", 1)[-1] + " · " + name
        return cls(ident, int(start), int(age), int(cpu), int(memory),
                   stop in ("1", "2"), state, name, location, int(work), stop == "2")

    def values(self):
        return (self.name, self.ident, self.state, percent(self.cpu),
                f"{self.memory:,}" if self.memory >= 0 else "—", duration(self.age/1000))


class TaskManager(ttk.Frame):
    def __init__(self, parent, send):
        super().__init__(parent, padding=12)
        self.send = send
        self.cards = []
        self.charts = []
        self.sort_by = "kind"
        self.reverse = False
        self.dialog = None
        group = ttk.Frame(self)
        group.pack(fill="x")
        for i, title in enumerate(("CPU · C3", "Heap · C3", "Temperatur", "GPU · Pico", "Co-pro · ESP8266")):
            group.columnconfigure(i, weight=1, uniform="cards")
            card = tk.Frame(group, bg="#0d1c2b", padx=9, pady=9)
            card.grid(row=0, column=i, padx=3, sticky="nsew")
            parts = []
            for label, color, size in ((title,"#a9bccf",9), ("—","#70e5c1",13), ("","#b3c9db",9)):
                item = tk.Label(card, text=label, bg="#0d1c2b", fg=color, anchor="w",
                                font=("Segoe UI", size, "bold" if size==13 else "normal"))
                item.pack(fill="x")
                parts.append(item)
            self.cards.append(parts[1:])
            chart = tk.Canvas(card, width=96, height=22, bg="#0d1c2b", highlightthickness=0)
            chart.pack(fill="x", pady=(4, 0))
            self.charts.append(chart)
        actions = ttk.Frame(self)
        actions.pack(fill="x", pady=8)
        self.info = ttk.Label(actions)
        self.info.pack(side="left")
        self.stop = ttk.Button(actions, text="End Task", command=self.end)
        self.stop.pack(side="right")
        self.props = ttk.Button(actions, text="Properties", command=self.properties)
        self.props.pack(side="right", padx=6)
        self.note = ttk.Label(self, text="Memori dalam byte · CPU dari sampel scheduler")
        self.note.pack(side="bottom", anchor="w")
        columns = ("name", "ident", "state", "cpu", "memory", "age")
        self.table = ttk.Treeview(self, show="headings", columns=columns, selectmode="browse", height=6)
        for key, title, width in zip(columns, ("Program / task","ID","Status","CPU","Memori (B)","Uptime"),
                                     (180,105,110,75,108,104)):
            self.table.heading(key, text=title, command=lambda k=key: self.sort(k))
            self.table.column(key, width=width, anchor="e" if key in columns[3:] else "w")
        self.table.tag_configure("A", foreground="#70e5c1")
        self.table.tag_configure("P", foreground="#ffbd78")
        scroll = ttk.Scrollbar(self, command=self.table.yview)
        scroll.pack(side="right", fill="y")
        self.table.configure(yscrollcommand=scroll.set)
        self.table.pack(fill="both", expand=True)
        self.table.bind("<<TreeviewSelect>>", self.controls)
        self.table.bind("<Double-1>", lambda e: self.properties())
        self.table.bind("<Return>", lambda e: self.properties())
        self.reset()

    def reset(self):
        self.rows = {}
        self.history = [[] for _ in self.cards]
        for chart in self.charts:
            chart.delete("all")
        self.batch = self.previous = self.pending_stop = None
        self.next_query = self.deadline = self.fresh = 0
        self.info.configure(text="Menunggu statistik C3OS")
        self.note.configure(text="Klik dua kali untuk Properties")
        for i in range(5):
            self.card(i, "—", "")
        self.table.delete(*self.table.get_children())
        if self.dialog and self.dialog.winfo_exists():
            self.dialog.destroy()
        self.controls()

    def card(self, i, value, detail):
        self.cards[i][0].configure(text=value)
        self.cards[i][1].configure(text=detail)

    def plot(self, index, value, scale):
        history = self.history[index]
        history.append(value)
        del history[:-45]
        chart = self.charts[index]
        chart.delete("all")
        width = max(96, chart.winfo_width()) - 2
        chart.create_line(0, 21, width, 21, fill="#284258")
        last = None
        for i, point in enumerate(history):
            if point is None or point < 0:
                last = None
                continue
            x = width * (45-len(history)+i) / 44
            y = 20 - 18 * min(1, point / max(1, scale))
            if last:
                chart.create_line(*last, x, y, fill="#70e5c1", width=2)
            last = x, y
        if last:
            chart.create_oval(x-2, y-2, x+2, y+2, fill="#70e5c1", outline="")

    def poll(self, now):
        if self.deadline and now >= self.deadline:
            self.batch = None
            self.deadline = self.fresh = 0
            self.info.configure(text="Statistik belum tersedia")
            self.note.configure(text="E_TASKS · Periksa firmware Task Manager di ESP32-C3. Mencoba ulang…")
            self.next_query = now + 3
            self.controls()
        if self.pending_stop and now >= self.pending_stop[1]:
            self.pending_stop = None
            self.note.configure(text="Perintah berhenti belum terkonfirmasi")
            self.controls()
        if now >= self.next_query and not self.deadline:
            self.deadline = now + 4
            self.next_query = now + 1
            self.send("@D TASKS")

    def receive(self, line):
        op, _, payload = line.partition(" ")
        if op == "STOP":
            if payload != "OK":
                self.pending_stop = None
                self.note.configure(text="Ditolak · proses berubah atau dilindungi")
            else:
                self.note.configure(text="Menunggu proses selesai…")
            self.next_query = 0
            self.controls()
        elif op == "BEGIN":
            self.batch = None
            values = list(map(int, payload.split()))
            if len(values) == 14:
                self.batch = values, {}
        elif op == "ROW" and self.batch:
            row = Task.parse(payload)
            self.batch[1][row.key] = row
        elif op == "END" and self.batch:
            header, rows = self.batch
            self.batch = None
            self.deadline = 0
            if len(rows) != int(payload):
                self.note.configure(text="Data belum lengkap · memperbarui ulang")
                return
            self.apply(header, rows)

    def apply(self, h, rows):
        ms, mhz, cpu, total, free, temp, pico, up, busy, updates, uart, heap, seconds, count = h
        self.card(0, percent(cpu), f"{mhz} MHz")
        self.card(1, f"{(total-free)/1024:.0f} KiB", f"dari {total/1024:.0f} KiB")
        self.card(2, "—" if temp == -10000 else f"{temp/10:.1f} °C", "Chip ESP32-C3")
        self.card(4, f"{heap/1024:.1f} KiB" if heap >= 0 else ("Aktif" if uart else "—"),
                  ("Free · " if heap >= 0 else "") + (duration(seconds) if seconds >= 0 else ("UART" if uart else "Belum ada RX")))
        self.card(3, "Online" if pico else "Offline", duration(up) if pico==2 else "C3EC")
        render = None
        if self.previous:
            dt = (ms - self.previous[0]) & 0xffffffff
            if 100 <= dt <= 5000:
                if pico == self.previous[6] == 2 and up >= self.previous[7]:
                    use = ((busy-self.previous[8]) & 0xffffffff) / (10*dt)
                    rate = ((updates-self.previous[9]) & 0xffffffff)*1000/dt
                    if use <= 101:
                        render = min(100,use)
                        self.card(3, f"{render:.1f}%", f"Render · {rate:.1f}/s")
                for key, row in rows.items():
                    if row.kind == "Prism" and key in self.rows:
                        work = (row.work-self.rows[key].work) & 0xffffffff
                        row.cpu = min(1000, int(work/dt))
        self.plot(0, cpu, 1000)
        self.plot(1, total-free, total)
        self.plot(2, temp, 1000)
        self.plot(3, render, 100)
        self.plot(4, heap, max(81920, heap))
        self.previous = h
        self.rows = rows
        self.fresh = time.monotonic()
        shown = sum(r.kind != "Prism" for r in rows.values())
        self.info.configure(text=f"{shown}/{count} task OS   ·   C3 {duration(ms/1000)}")
        if self.pending_stop and self.pending_stop[0] not in rows:
            self.note.configure(text="Proses telah berhenti")
            self.pending_stop = None
        elif not self.pending_stop:
            self.note.configure(text="CPU estimasi · Memori puncak stack atau alokasi Prism · Uptime FreeRTOS sejak terpantau")
        self.render()

    def sort(self, column):
        self.reverse = not self.reverse if self.sort_by == column else column in ("cpu","memory","age")
        self.sort_by = column
        self.render()

    def render(self):
        for key in self.table.get_children():
            if key not in self.rows:
                self.table.delete(key)
        ordered = sorted(self.rows.values(), key=lambda r: getattr(r, self.sort_by), reverse=self.reverse)
        for i, row in enumerate(ordered):
            if self.table.exists(row.key):
                self.table.item(row.key, values=row.values())
                self.table.move(row.key, "", i)
            else:
                self.table.insert("", i, iid=row.key, values=row.values(), tags=(row.ident[0],))
        self.controls()
        if self.dialog and self.dialog.winfo_exists():
            self.update_properties()

    def selected(self):
        selection = self.table.selection()
        return self.rows.get(selection[0]) if selection else None

    def controls(self, event=None):
        row = self.selected()
        self.props.configure(state="normal" if row else "disabled")
        enabled = row and row.can_stop and not self.pending_stop and self.fresh
        self.stop.configure(state="normal" if enabled else "disabled",
                            text="End Task" if not row or not row.force else "Force End Task")

    def end(self):
        row = self.selected()
        if not row or not row.can_stop or self.pending_stop:
            return
        key, name, force = row.key, row.name, row.force
        if not messagebox.askyesno("End Task", f"Hentikan {row.name} ({row.ident})?\n{row.warning}", parent=self):
            return
        current = self.rows.get(key)
        if (not current or not current.can_stop or current.force != force or
                current.name != name or self.pending_stop or not self.fresh or
                time.monotonic() - self.fresh > 4):
            self.note.configure(text="Data proses sudah berubah. Pilih ulang.")
            return
        self.pending_stop = row.key, time.monotonic() + 6
        self.controls()
        mode = "FORCE " if force else ""
        self.send(f"@D STOP {mode}{current.ident} {current.start}")

    def properties(self):
        row = self.selected()
        if not row:
            return
        if self.dialog and self.dialog.winfo_exists():
            self.dialog.destroy()
        self.detail_key = row.key
        self.dialog = tk.Toplevel(self)
        self.dialog.title("Properties · " + row.name)
        self.dialog.transient(self.winfo_toplevel())
        self.details = ttk.Label(self.dialog, padding=20, font=("Consolas", 11), justify="left", wraplength=530)
        self.details.pack(fill="both", expand=True)
        self.update_properties()

    def update_properties(self):
        row = self.rows.get(self.detail_key)
        if not row:
            self.details.configure(text="Proses sudah tidak terpantau.")
            return
        memory = "Alokasi Prism" if row.kind == "Prism" else "Puncak stack"
        cpu = "Waktu step Prism" if row.kind == "Prism" else "CPU (sampel)"
        age = "Terpantau" if row.ident.startswith("T") else "Uptime"
        self.details.configure(text="\n".join(f"{key:<18} {value}" for key,value in (
            ("Nama",row.name),("ID",row.ident),("Jenis",row.kind),("Status",row.state),
            (age,duration(row.age/1000)),(memory,row.values()[4]+" byte"),(cpu,percent(row.cpu)),
            ("Prosesor",f"ESP32-C3 · {self.previous[1]} MHz"),("Lokasi",row.location),("End Task",row.stop_label))))
