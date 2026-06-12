.intel_syntax noprefix
.code64

.extern kernel_main
.extern bss_start
.extern bss_end

.section .text
.global _start64
.type _start64, @function
_start64:
    mov rsp, offset stack64_top

    mov rdi, offset bss_start
    mov rcx, offset bss_end
    sub rcx, rdi
    xor al, al
    rep stosb

    xor rbp, rbp

    call kernel_main

1:
    cli
    hlt
    jmp 1b

.section .bss
.align 16
stack64_bottom:
    .zero 65536
.global stack64_top
stack64_top:

.global stack_top
.set stack_top, stack64_top

.global pdpt
.set pdpt, 0x102000

.global pml4
.set pml4, 0x101000
