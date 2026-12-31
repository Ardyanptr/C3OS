"""One desktop window for Publisher, C3Desk and the local video server."""
import os
import threading
import tkinter as tk
from tkinter import messagebox, ttk
import webbrowser

from c3video_server import DEFAULT_FOLDER, DEFAULT_PORT, VideoServer, lan_host
from publisher_gui import Publisher


class VideoPanel(ttk.Frame):
    def __init__(self, parent):
        super().__init__(parent, padding=24)
        self.server = None
        self.thread = None
        self.base = ""
        self.status = tk.StringVar(value="Menyiapkan server…")
        self.catalog = tk.StringVar()

        ttk.Label(self, text="C3Video", font=("Segoe UI", 20, "bold")).pack(anchor="w")
        ttk.Label(self, textvariable=self.status, wraplength=720).pack(anchor="w", pady=(6, 16))
        ttk.Label(self, text="Alamat katalog untuk Online Player").pack(anchor="w")
        ttk.Entry(self, textvariable=self.catalog, state="readonly").pack(fill="x")

        actions = ttk.Frame(self)
        actions.pack(fill="x", pady=10)
        self.copy_button = ttk.Button(actions, text="Salin alamat", command=self.copy_catalog,
                                      state="disabled")
        self.open_button = ttk.Button(actions, text="Buka di browser", command=self.open_browser,
                                      state="disabled")
        for button in (self.copy_button, self.open_button):
            button.pack(side="left", padx=(0, 8))
        ttk.Button(actions, text="Buka folder video", command=self.open_folder).pack(side="left")

        controls = ttk.Frame(self)
        controls.pack(fill="x", pady=(18, 0))
        self.start_button = ttk.Button(controls, text="Jalankan server", command=self.start)
        self.start_button.pack(side="left", padx=(0, 8))
        self.reload_button = ttk.Button(controls, text="Muat ulang katalog", command=self.restart,
                                        state="disabled")
        self.reload_button.pack(side="left", padx=(0, 8))
        self.stop_button = ttk.Button(controls, text="Hentikan server", command=self.stop,
                                      state="disabled")
        self.stop_button.pack(side="left")
        ttk.Label(self, text="ESP32-C3 dan PC perlu berada di jaringan yang sama. "
                            "Akses katalog di LAN tanpa sandi.",
                  wraplength=650).pack(anchor="w", pady=(18, 0))

    def start(self):
        if self.server is not None:
            return
        try:
            host = lan_host()
            server = VideoServer(host, DEFAULT_PORT, DEFAULT_FOLDER)
        except OSError as exc:
            self.status.set(f"Server gagal mulai. {exc}")
            return

        self.server = server
        self.thread = threading.Thread(target=server.serve_forever,
                                       kwargs={"poll_interval": 0.1}, daemon=True)
        self.thread.start()
        self.base = f"http://{host}:{server.server_port}"
        self.catalog.set(self.base + "/catalog.json")
        self.status.set(f"Aktif · {len(server.videos) - 1} video di C3Videos")
        self.set_controls(True)

    def stop(self):
        if self.server is None:
            return
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
        self.server = self.thread = None
        self.base = ""
        self.catalog.set("")
        self.status.set("Server berhenti")
        self.set_controls(False)

    def restart(self):
        self.stop()
        self.start()

    def set_controls(self, running):
        self.start_button.configure(state="disabled" if running else "normal")
        for button in (self.copy_button, self.open_button, self.reload_button, self.stop_button):
            button.configure(state="normal" if running else "disabled")

    def copy_catalog(self):
        self.clipboard_clear()
        self.clipboard_append(self.catalog.get())

    def open_browser(self):
        webbrowser.open(self.base + "/")

    def open_folder(self):
        try:
            DEFAULT_FOLDER.mkdir(parents=True, exist_ok=True)
            os.startfile(DEFAULT_FOLDER)
        except OSError as exc:
            messagebox.showerror("Folder video", str(exc), parent=self)


def main():
    root = tk.Tk()
    root.title("C3 Studio")
    root.geometry("1120x790")
    root.minsize(970, 748)
    tabs = ttk.Notebook(root)
    tabs.pack(fill="both", expand=True)
    video = VideoPanel(tabs)
    publisher_tab = tk.Frame(tabs)
    desk = None

    def before_usb():
        if desk is not None and desk.usb:
            if desk.upload or desk.rc_busy:
                messagebox.showinfo("C3Desk aktif", "Tunggu operasi C3Desk selesai.", parent=root)
                return False
            desk.close_port("Port dilepas untuk Publisher")
        return True

    publisher = Publisher(publisher_tab, before_usb=before_usb)
    try:
        from c3desk import DeskTab
        desk = DeskTab(tabs, can_connect=lambda: not publisher.busy)
        desk_tab = desk
    except ModuleNotFoundError as exc:
        if exc.name != "serial":
            raise
        desk_tab = ttk.Frame(tabs, padding=24)
        ttk.Label(desk_tab, text="C3Desk memerlukan pyserial. Jalankan python -m pip install pyserial.").pack(anchor="w")

    tabs.add(publisher_tab, text="Publisher")
    tabs.add(desk_tab, text="C3Desk")
    tabs.add(video, text="Server lokal")
    tabs.select(video)

    def close():
        if publisher.busy:
            publisher.close()
            return
        if desk is not None and desk.usb:
            if desk.upload or desk.rc_busy:
                messagebox.showinfo("C3Desk aktif", "Tunggu operasi C3Desk selesai.", parent=root)
                return
            desk.close_port("Terputus")
        video.stop()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", close)
    root.after_idle(video.start)
    root.mainloop()


if __name__ == "__main__":
    main()
