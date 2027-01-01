Import("env")

import os
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def prepare_link_archive(source, output, readelf, rust_dir):
    attributes = subprocess.check_output([str(readelf), "-A", str(source)], text=True)
    legacy_arch = "rv32i2p0_m2p0_c2p0"
    llvm_arch = "rv32i2p1_m2p0_c2p0"
    compatible_arches = {legacy_arch, llvm_arch, llvm_arch + "_zmmul1p0", llvm_arch + "_zmmul1p0_zca1p0"}
    expected_blocks = {
        (
            "Attribute Section: riscv",
            "File Attributes",
            "Tag_RISCV_stack_align: 16-bytes",
            f'Tag_RISCV_arch: "{arch}"',
        )
        for arch in compatible_arches
    }
    members = attributes.strip().split("File: ")[1:]
    if not members:
        raise ValueError(f"No ELF members found in {source}")
    for member in members:
        name, *lines = member.splitlines()
        if tuple(line.strip() for line in lines if line.strip()) not in expected_blocks:
            raise ValueError(f"Unexpected RISC-V attributes in {name}; cannot normalize this object")

    sysroot = subprocess.check_output(["rustc", "--print", "sysroot"], cwd=rust_dir, text=True).strip()
    version = subprocess.check_output(["rustc", "-vV"], cwd=rust_dir, text=True)
    host = next(line.split(": ", 1)[1] for line in version.splitlines() if line.startswith("host: "))
    executable_suffix = ".exe" if os.name == "nt" else ""
    objcopy = Path(sysroot) / "lib" / "rustlib" / host / "bin" / f"rust-objcopy{executable_suffix}"

    # M and C already cover Zmmul and Zca. RV32I 2.0 also covers the emitted
    # RV32I 2.1 instructions, and ld 2.35 requires the same I version as GCC.
    # Keep the 16-byte stack alignment while writing the legacy arch tag.
    file_attributes = b"\x04\x10\x05" + legacy_arch.encode("ascii") + b"\0"
    subsection = b"\x01" + (5 + len(file_attributes)).to_bytes(4, "little") + file_attributes
    vendor = b"riscv\0" + subsection
    with TemporaryDirectory(dir=output.parent) as directory:
        section = Path(directory) / "attributes.bin"
        section.write_bytes(b"A" + (4 + len(vendor)).to_bytes(4, "little") + vendor)
        normalized = Path(directory) / output.name
        # GNU ld 2.35 cannot process the ULEB128 relocations in the built-in
        # libraries' DWARF. Preserve the original Cargo archive for debugging.
        subprocess.run(
            [str(objcopy), "--strip-debug", "--update-section",
             f".riscv.attributes={section}", str(source), str(normalized)],
            check=True,
        )
        if not output.exists() or output.read_bytes() != normalized.read_bytes():
            normalized.replace(output)

root = Path(env.subst("$PROJECT_DIR"))
rust = root / "c3rust"
target = "riscv32imc-unknown-none-elf"
target_dir = Path(env.subst("$BUILD_DIR")).resolve() / "cargo"

subprocess.run(
    ["cargo", "build", "--locked", "--release", "--target", target,
     "--target-dir", str(target_dir)],
    cwd=rust,
    check=True
)

release = target_dir / target / "release"
toolchain = Path(env.PioPlatform().get_package_dir("toolchain-riscv32-esp"))
readelf = toolchain / "bin" / ("riscv32-esp-elf-readelf.exe" if os.name == "nt" else "riscv32-esp-elf-readelf")
link_archive = release / "libc3rust-platformio.a"
prepare_link_archive(release / "libc3rust.a", link_archive, readelf, rust)
env.Append(LIBS=[env.File(str(link_archive))])
