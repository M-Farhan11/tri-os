; ---------------------------------------------------------------------------
; Interrupt entry stubs.
; The CPU jumps to a different stub per vector, because it does not otherwise
; tell the handler which interrupt happened. Every stub pushes its number and
; joins a common path that saves the registers and calls C++.
;
; Vectors 0-31 are CPU exceptions, 32-47 are hardware interrupts (IRQ 0-15).
; ---------------------------------------------------------------------------
bits 32

global interrupt_stubs
global idt_load
extern interrupt_dispatch

section .text

; Some exceptions make the CPU push an error code. For the rest the stub pushes
; a 0, so the stack layout (struct InterruptFrame) is always the same.
%macro STUB 1
stub_%1:
    %if !(%1 == 8 || (%1 >= 10 && %1 <= 14) || %1 == 17 || %1 == 21 || %1 == 29 || %1 == 30)
    push dword 0
    %endif
    push dword %1
    jmp common_stub
%endmacro

%assign i 0
%rep 48
    STUB i
    %assign i i + 1
%endrep

common_stub:
    pushad                          ; eax ecx edx ebx esp ebp esi edi
    cld                             ; the interrupted code may have set DF
    push esp                        ; argument: pointer to the saved frame
    call interrupt_dispatch
    add esp, 4
    popad
    add esp, 8                      ; drop the vector and the error code
    iretd                           ; restores EIP, CS and EFLAGS together

; void idt_load(const void* descriptor)
idt_load:
    mov eax, [esp + 4]
    lidt [eax]
    ret

section .rodata
; Address of every stub, indexed by vector, so C++ can fill the IDT.
interrupt_stubs:
%assign i 0
%rep 48
    dd stub_%+i
    %assign i i + 1
%endrep
