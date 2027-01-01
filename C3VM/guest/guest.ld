OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0, LENGTH = 16K }
SECTIONS {
    .text : { KEEP(*(.start)) *(.text*) } > RAM
    .rodata : { *(.rodata*) } > RAM
    .data : { *(.data*) *(.sdata*) } > RAM
    .bss (NOLOAD) : { *(.bss*) *(.sbss*) *(COMMON) } > RAM
    ASSERT(. <= 0x3c00, "guest must leave 1 KiB for boot stack")
    /DISCARD/ : { *(.comment*) *(.eh_frame*) }
}
