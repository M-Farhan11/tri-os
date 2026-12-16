; ---------------------------------------------------------------------------
; CPU control instructions that C++ cannot express.
; ---------------------------------------------------------------------------
bits 32
section .text

global cpu_enable_interrupts
global cpu_disable_interrupts
global cpu_wait
global cpu_halt
global cpu_divide_by_zero

cpu_enable_interrupts:
    sti
    ret

cpu_disable_interrupts:
    cli
    ret

; Sleep until the next interrupt. STI takes effect only after the following
; instruction, so no interrupt can slip in between STI and HLT and be missed.
cpu_wait:
    sti
    hlt
    ret

; Stop for good.
cpu_halt:
    cli
    hlt
    jmp cpu_halt

; Deliberately raise exception 0, used by the "crash" command.
cpu_divide_by_zero:
    mov eax, 1
    xor edx, edx
    xor ecx, ecx
    div ecx
    ret
