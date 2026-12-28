"""Build or verify a PRSM v1 package. Uses only the Python standard library."""
import argparse
import json
import re
import struct
import zlib
from pathlib import Path


def validate(entries):
    if not 1 <= len(entries) <= 16 or sum(map(len, entries.values())) > 98304:
        raise ValueError("Package exceeds limits")
    for name, data in entries.items():
        if (not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,47}", name)
                or ".." in name or len(data) > 65536):
            raise ValueError(f"Invalid entry {name!r}")
    manifest = entries["manifest.json"]
    if len(manifest) > 3072:
        raise ValueError("Manifest too long")
    doc = json.loads(manifest)
    if doc["schema"] != 1:
        raise ValueError("Unsupported schema")
    if doc["runtime"] == "lua" and not 0 < len(entries[doc["entrypoint"]]) <= 16384:
        raise ValueError("Invalid script size")


def pack(folder):
    entries = {}
    for path in sorted(folder.iterdir()):
        if not path.is_file() or path.is_symlink():
            raise ValueError("Only flat packages supported")
        entries[path.name] = path.read_bytes()
    validate(entries)
    out = bytearray(b"PRSM\x01")
    out.append(len(entries))
    for name, data in entries.items():
        out.extend(struct.pack("<BII", len(name), len(data), zlib.crc32(data)))
        out.extend(name.encode("ascii"))
        out.extend(data)
    return bytes(out)


def verify(blob):
    if len(blob) < 6 or blob[:5] != b"PRSM\x01":
        raise ValueError("Bad header")
    offset = 6
    entries = {}
    for _ in range(blob[5]):
        size, length, crc = struct.unpack_from("<BII", blob, offset)
        offset += 9
        name = blob[offset:offset + size].decode("ascii")
        offset += size
        data = blob[offset:offset + length]
        offset += length
        if name in entries or len(data) != length or zlib.crc32(data) != crc:
            raise ValueError("Duplicate, truncated or corrupt entry")
        entries[name] = data
    if offset != len(blob):
        raise ValueError("Trailing data")
    validate(entries)
    return entries


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", nargs="?", type=Path)
    args = parser.parse_args()
    if args.output:
        blob = pack(args.source)
        verify(blob)
        with args.output.open("xb") as f:
            f.write(blob)
    else:
        verify(args.source.read_bytes())
    print("PRSM v1 OK")
