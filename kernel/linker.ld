/* The kernel is a flat binary that runs at 1 MB. .text.entry must come first
   because stage 2 jumps to the very first byte. */
ENTRY(_start)

SECTIONS
{
    . = 0x100000;

    .text   : { *(.text.entry) *(.text .text.*) }
    .user_text : ALIGN(4096) {
        __user_start = .;
        *(.user_text .user_text.*)
        . = ALIGN(4096);
        __user_end = .;
    }
    .rodata : ALIGN(16) { *(.rodata .rodata.*) }
    .data   : ALIGN(16) { __data_start = .; *(.data .data.*) }

    /* Not stored in the image; entry.asm fills it with zeros. */
    .bss    : ALIGN(16) {
        __bss_start = .;
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    }
    __kernel_end = .;

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
