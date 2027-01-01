.section .start,"ax"
.global _start
_start:
    addi x1, x0, 3
1:  add x2, x2, x1
    addi x1, x1, -1
    bne x1, x0, 1b
    addi x0, x0, 1
    ebreak
