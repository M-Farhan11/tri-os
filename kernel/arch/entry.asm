; ---------------------------------------------------------------------------
; Kernel entry point. Stage 2 jumps here in 32-bit protected mode.
; ---------------------------------------------------------------------------
bits 32

global _start
extern __bss_start
extern __bss_end
extern kernel_main

section .text.entry progbits alloc exec nowrite align=16
_start:
    cli
    cld
    ; C++ expects zeroed globals, but .bss is not in the image. Clear it before
    ; using the stack, because the stack itself lives in .bss.
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    shr ecx, 2
    rep stosd

    mov esp, stack_top
    xor ebp, ebp

    call kernel_main

.halt:                              ; kernel_main should never return
    cli
    hlt
    jmp .halt

section .bss
align 16
stack_bottom: resb 16384
stack_top:
