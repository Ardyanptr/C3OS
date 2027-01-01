from pathlib import Path

# Folder project
ROOT = Path(__file__).resolve().parent / "C3OS"

# Output
OUTPUT = Path("C3OS_CORE_PRINT.txt")

# HANYA SOURCE CORE YANG DIPRINT
FILES = [
    "src/main.cpp",

    # Boot
    "src/system16/boot/bootloader.cpp",

    # System loading
    "src/system16/loader.cpp",

    # Application core
    "src/system16/app.cpp",

    # Filesystem
    # "src/system16/C3FS/C3FS.cpp",
]


def remove_comments(text):
    """Hapus komentar // dan /* ... */."""
    import re

    # Hapus block comment
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)

    # Hapus single-line comment
    text = re.sub(r"//.*", "", text)

    return text


def clean_code(text):
    text = remove_comments(text)

    lines = []

    for line in text.splitlines():
        line = line.rstrip()

        # Buang baris kosong
        if not line.strip():
            continue

        lines.append(line)

    return "\n".join(lines)


with OUTPUT.open("w", encoding="utf-8") as out:

    out.write("C3OS - CORE SOURCE CODE\n")
    out.write("=" * 60 + "\n\n")

    total_lines = 0

    for relative_path in FILES:

        path = ROOT / relative_path

        if not path.exists():
            print(f"[SKIP] {relative_path}")
            continue

        print(f"[+] Processing: {relative_path}")

        text = path.read_text(
            encoding="utf-8",
            errors="replace"
        )

        cleaned = clean_code(text)
        lines = cleaned.splitlines()

        total_lines += len(lines)

        # Pemisah antar file
        out.write("\n")
        out.write("=" * 60 + "\n")
        out.write(f"FILE: {relative_path}\n")
        out.write("=" * 60 + "\n\n")

        out.write(cleaned)
        out.write("\n")

        print(f"    {len(lines)} lines")


print()
print("=" * 60)
print("DONE!")
print(f"Total lines : {total_lines}")
print(f"Output      : {OUTPUT}")
print("=" * 60)
