; ---------------------------------------------------------------------------
; CPU control instructions that C++ cannot express.
; ---------------------------------------------------------------------------
bits 32
section .text

global cpu_enable_interrupts
global cpu_disable_interrupts
global cpu_wait
global cpu_halt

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
