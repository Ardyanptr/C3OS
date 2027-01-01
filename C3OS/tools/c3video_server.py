from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from contextlib import contextmanager
import argparse
import json
import shutil
import socket
import struct
import subprocess
import threading
import zlib

FPS = 10
DEFAULT_FOLDER = Path(__file__).resolve().parents[2] / "C3Videos"
DEFAULT_PORT = 8765
VIDEO_EXTENSIONS = {".mp4", ".webm", ".mkv", ".mov"}


def video_files(folder):
    return sorted(p for p in folder.iterdir() if p.is_file() and not p.is_symlink()
                  and p.suffix.lower() in VIDEO_EXTENSIONS)


def catalog_entry(index, path):
    return dict(title=path.stem if path else "OLED test", url=f"/v/{index}.c3v")


def ffmpeg_arguments(path):
    source = ["-i", str(path)] if path else [
        "-f", "lavfi", "-i", f"testsrc2=size=128x64:rate={FPS}:duration=10"]
    return ["-nostdin", "-loglevel", "error", "-protocol_whitelist", "file,pipe",
            *source, "-an", "-vf",
            f"fps={FPS},scale=128:64:force_original_aspect_ratio=decrease,pad=128:64:(ow-iw)/2:(oh-ih)/2,format=gray",
            "-pix_fmt", "gray", "-f", "rawvideo", "pipe:1"]


class VideoServer(ThreadingHTTPServer):
    def __init__(self, host, port, folder):
        self.ffmpeg = shutil.which("ffmpeg")
        if not self.ffmpeg:
            raise OSError("Install FFmpeg dan tambahkan ke PATH.")
        folder.mkdir(parents=True, exist_ok=True)
        self.videos = [None, *video_files(folder)]
        self.slot = threading.BoundedSemaphore(1)
        self.stream_lock = threading.Lock()
        self.encoder = None
        self.closing = False
        super().__init__((host, port), Video)

    @contextmanager
    def encode_video(self, args):
        with self.stream_lock:
            if self.closing:
                raise ConnectionAbortedError()
            proc = self.encoder = subprocess.Popen(
                [self.ffmpeg, *args], stdout=subprocess.PIPE,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            yield proc
        finally:
            with self.stream_lock:
                if proc.poll() is None:
                    proc.kill()
                self.encoder = None
            proc.stdout.close()
            proc.wait()

    def server_close(self):
        with self.stream_lock:
            self.closing = True
            if self.encoder is not None and self.encoder.poll() is None:
                self.encoder.kill()
        super().server_close()


def lan_host():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.connect(("192.0.2.1", 80))
        return sock.getsockname()[0]


# C3V1: width, height, fps (u8), then records <length:u16, crc32:u32, payload>.
# Payload is page-major SSD1315 data, raw when length=1024, otherwise RLE (count,value).
def encode(frame):
    page = bytearray(1024)
    for i, pixel in enumerate(frame):
        if pixel >= 128:
            page[(i // 1024) * 128 + i % 128] |= 1 << ((i // 128) % 8)
    runs = bytearray()
    for value in page:
        if runs and runs[-1] == value and runs[-2] < 255:
            runs[-2] += 1
        else:
            runs.extend((1, value))
    payload = runs if len(runs) < len(page) else page
    return struct.pack("<HI", len(payload), zlib.crc32(page)) + payload


class Video(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/favicon.ico":
            self.send_response(204)
            self.end_headers()
            return
        if self.path == "/":
            data = Path(__file__).with_name("c3video.html").read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path == "/catalog.json":
            data = json.dumps([catalog_entry(i, path)
                               for i, path in enumerate(self.server.videos)]).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        paths = {f"/v/{i}.c3v": p for i, p in enumerate(self.server.videos)}
        if self.path not in paths:
            return self.send_error(404)
        if not self.server.slot.acquire(False):
            return self.send_error(503)
        try:
            self.stream(paths[self.path])
        except (ConnectionError, TimeoutError):
            pass
        finally:
            self.server.slot.release()

    def stream(self, path):
        with self.server.encode_video(ffmpeg_arguments(path)) as proc:
            self.connection.settimeout(300)
            frame = proc.stdout.read(8192)
            if len(frame) != 8192:
                return self.send_error(502, "No video frames")
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.end_headers()
            self.wfile.write(b"C3V1" + bytes((128, 64, FPS)))
            while len(frame) == 8192:
                self.wfile.write(encode(frame))
                frame = proc.stdout.read(8192)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--folder", type=Path, default=DEFAULT_FOLDER)
    parser.add_argument("--host")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    args = parser.parse_args()
    try:
        args.host = args.host or lan_host()
        server = VideoServer(args.host, args.port, args.folder)
    except OSError as exc:
        parser.error(str(exc))
    with server:
        base = f"http://{args.host}:{server.server_port}"
        print("Folder video:", args.folder)
        print(f"Video terdeteksi: {len(server.videos)-1}")
        for i, path in enumerate(server.videos):
            print(f"  {path.name if path else 'OLED test'} -> {base}/v/{i}.c3v")
        print(f"Buka di browser untuk menonton: {base}/")
        print("Server siap. Biarkan jendela ini terbuka. Restart jika menambah file.")
        print(f"Katalog: http://{args.host}:{server.server_port}/catalog.json", flush=True)
        print("Akses LAN tanpa sandi. Ctrl+C untuk berhenti.", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
