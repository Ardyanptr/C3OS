from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import argparse
import json
import shutil
import socket
import struct
import subprocess
import zlib

FPS = 10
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
            data = json.dumps([dict(title=path.stem if path else "OLED test", url=f"/v/{i}.c3v")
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
        source = ["-i", str(path)] if path else [
            "-f", "lavfi", "-i", "testsrc2=size=128x64:rate=10:duration=10"]
        cmd = ["ffmpeg", "-nostdin", "-loglevel", "error", "-protocol_whitelist",
               "file,pipe", *source, "-an", "-vf",
               "fps=10,scale=128:64:force_original_aspect_ratio=decrease,pad=128:64:(ow-iw)/2:(oh-ih)/2,format=gray",
               "-pix_fmt", "gray", "-f", "rawvideo", "pipe:1"]
        with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
            try:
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
            finally:
                if proc.poll() is None:
                    proc.kill()


def main():
    import threading
    parser = argparse.ArgumentParser()
    parser.add_argument("--folder", type=Path, default=Path(__file__).resolve().parents[2] / "C3Videos")
    parser.add_argument("--host")
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    if not shutil.which("ffmpeg"):
        parser.error("Install FFmpeg dan tambahkan ke PATH.")
    if not args.host:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.connect(("192.0.2.1", 80))
            args.host = sock.getsockname()[0]
    args.folder.mkdir(exist_ok=True)
    with ThreadingHTTPServer((args.host, args.port), Video) as server:
        server.slot = threading.BoundedSemaphore(1)
        server.videos = [None] + sorted(p for p in args.folder.iterdir() if p.is_file()
            and not p.is_symlink() and p.suffix.lower() in {".mp4", ".webm", ".mkv", ".mov"})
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
