.intel_syntax noprefix
.code32

.section .multiboot, "a"
.align 4
    .long 0x1BADB002
    .long 0x03
    .long -(0x1BADB002 + 0x03)

.section .text.start, "ax"
.global _start
_start:
    mov [multiboot_magic], eax
    mov [multiboot_info], ebx

    mov esi, offset kernel_data
    mov edi, 0x200000
    mov ecx, offset kernel_data_end
    sub ecx, offset kernel_data
    cld
    rep movsb

    mov eax, offset pdpt_32
    or  eax, 0x3
    mov [pml4_32], eax

    mov eax, offset pd_32
    or  eax, 0x3
    mov [pdpt_32], eax

    mov ecx, 0
1:
    mov eax, 0x200000
    mul ecx
    or  eax, 0x83
    mov [pd_32 + ecx * 8], eax
    inc ecx
    cmp ecx, 512
    jne 1b

    mov eax, cr4
    or  eax, 0x00000020
    mov cr4, eax

    mov ecx, 0xC0000080
    rdmsr
    or  eax, 0x00000100
    wrmsr

    mov eax, offset pml4_32
    mov cr3, eax

    mov eax, cr0
    or  eax, 0x80000000
    mov cr0, eax

    .byte 0x48
    lgdt [gdt64_desc_32]

    .byte 0xEA
    .long 0x200000
    .word 0x08

.align 16
gdt64_32:
    .quad 0x0000000000000000
    .quad 0x0020980000000000
gdt64_end_32:
gdt64_desc_32:
    .word gdt64_end_32 - gdt64_32 - 1
    .long gdt64_32
    .long 0

.section .data
.align 4096
pml4_32:
    .zero 4096
.align 4096
pdpt_32:
    .zero 4096
.align 4096
pd_32:
    .zero 4096

.section .kernel_data, "a"
.align 1
kernel_data:
.incbin "kernel64.flat"
kernel_data_end:

.section .bss
.align 4
multiboot_magic:
    .zero 4
multiboot_info:
    .zero 4

.align 16
stub_stack_bottom:
    .zero 16384
stub_stack_top:
