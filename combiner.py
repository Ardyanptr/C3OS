from pathlib import Path

root = Path(__file__).resolve().parent
extensions = {".cpp", ".h", ".hpp", ".c"}

files = [
    p for p in root.rglob("*")
    if p.is_file()
    and p.suffix in extensions
    and not {".pio", ".git", "build", "target"}.intersection(p.relative_to(root).parts)
]

with open("combined.txt", "w", encoding="utf-8") as out:
    for file in sorted(files):
        out.write(f"\n{'=' * 60}\n")
        out.write(f"{file.relative_to(root)}\n")
        out.write(f"{'=' * 60}\n\n")
        out.write(file.read_text(encoding="utf-8", errors="ignore"))
        out.write("\n")

print(f"Done! {len(files)} files combined.")
