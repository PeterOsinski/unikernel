OUTPUT_FORMAT(elf32-i386)
ENTRY(_start)

SECTIONS
{
    . = 1M;

    .multiboot : {
        KEEP(*(.multiboot))
    }

    .text : {
        *(.text.start)
        *(.text*)
    }

    .data : {
        *(.data*)
    }

    .kernel_blob : {
        kernel_start = .;
        KEEP(*(.kernel*))
        kernel_end = .;
    }

    .bss : {
        bss32_start = .;
        *(.bss*)
        bss32_end = .;
    }

    /DISCARD/ : {
        *(.note*)
        *(.comment*)
        *(.eh_frame*)
    }
}
