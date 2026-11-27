@ Minimal program entry for binaries linked against the head unit's own glibc
@ 2.11. A modern crt1.o needs __libc_start_main@GLIBC_2.34, which that glibc
@ lacks. The dynamic loader has already initialised libc by the time it jumps
@ here, so it is enough to call main(argc, argv, envp) and pass its result to exit().
    .text
    .global _start
_start:
    mov     fp, #0
    mov     lr, #0
    ldr     r0, [sp]            @ argc
    add     r1, sp, #4          @ argv
    add     r2, r1, r0, lsl #2
    add     r2, r2, #4          @ envp = argv + argc + 1
    bic     sp, sp, #7          @ keep the stack 8-byte aligned (EABI)
    bl      main
    bl      exit

    .section .note.GNU-stack,"",%progbits
