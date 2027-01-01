.section .start,"ax"
.global _start
_start:
    li t0, 0x10000000
    li t1, 48
    li t2, 58
    li t3, 10
1:  sb t1, 0(t0)
    sb t3, 0(t0)
    li t4, 500000
2:  addi t4, t4, -1
    bnez t4, 2b
    addi t1, t1, 1
    blt t1, t2, 1b
    li t1, 48
    j 1b
