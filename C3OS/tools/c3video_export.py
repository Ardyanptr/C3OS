"""Export a self-contained C3Video catalog for a static HTTPS host."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from c3video_server import DEFAULT_FOLDER, FPS, catalog_entry, encode, ffmpeg_arguments, video_files


FRAME_BYTES = 128 * 64
CATALOG_LIMIT = 8192


def export_video(ffmpeg, source, destination, *, max_bytes=None):
    digest = hashlib.sha256()
    with destination.open("wb") as output, subprocess.Popen(
        [ffmpeg, *ffmpeg_arguments(source)], stdout=subprocess.PIPE,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    ) as process:
        try:
            header = b"C3V1" + bytes((128, 64, FPS))
            output.write(header)
            digest.update(header)
            frames = 0
            while frame := process.stdout.read(FRAME_BYTES):
                if len(frame) != FRAME_BYTES:
                    raise ValueError(f"Incomplete video frame in {source or 'OLED test'}")
                record = encode(frame)
                if max_bytes is not None and output.tell() + len(record) > max_bytes:
                    raise ValueError(f"{source or 'OLED test'} exceeds the GitHub file limit after conversion.")
                output.write(record)
                digest.update(record)
                frames += 1
            if process.wait() != 0 or not frames:
                raise ValueError(f"FFmpeg could not encode {source or 'OLED test'}")
        except BaseException:
            if process.poll() is None:
                process.kill()
            raise
    return digest.hexdigest()[:24]


def catalog_bytes(entries):
    return json.dumps(entries, ensure_ascii=True, separators=(",", ":")).encode()


def export(folder, destination, demo_only=False):
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise OSError("Install FFmpeg and add it to PATH.")
    destination = destination.resolve()
    if destination.exists():
        raise FileExistsError(f"{destination} already exists. Choose a new output folder.")
    sources = [None] if demo_only else [None, *video_files(folder)]
    entries = [catalog_entry("0" * 24, source) for source in sources]
    if len(catalog_bytes(entries)) > CATALOG_LIMIT:
        raise ValueError("The catalog exceeds 8 KiB. Reduce the number of videos or shorten titles.")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".c3video-", dir=destination.parent) as tmp:
        site = Path(tmp) / "site"
        media = site / "v"
        media.mkdir(parents=True)
        for entry, source in zip(entries, sources):
            partial = media / "encoding.part"
            name = export_video(ffmpeg, source, partial) + ".c3v"
            asset = media / name
            if asset.exists():
                partial.unlink()
            else:
                partial.rename(asset)
            entry["url"] = "/v/" + name
            print(f"{entry['title']}: {asset.stat().st_size:,} bytes")
        shutil.copyfile(Path(__file__).with_name("c3video.html"), site / "index.html")
        (site / "catalog.json").write_bytes(catalog_bytes(entries))
        site.rename(destination)
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--folder", type=Path, default=DEFAULT_FOLDER, help="Directory containing source videos")
    parser.add_argument("--output", type=Path, required=True, help="New directory for the static site")
    parser.add_argument("--demo-only", action="store_true", help="Export only the generated test pattern")
    args = parser.parse_args()
    try:
        destination = export(args.folder, args.output, args.demo_only)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"Static site is ready in {destination}")


if __name__ == "__main__":
    main()
