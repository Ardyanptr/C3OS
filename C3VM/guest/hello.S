.section .start,"ax"
.global _start
_start:
    la t0, message
    li t1, 0x10000000
1:  lbu t2, 0(t0)
    beqz t2, 2f
    sb t2, 0(t1)
    addi t0, t0, 1
    j 1b
2:  ebreak
.section .rodata
message: .asciz "Hello, C3VM!\n"
