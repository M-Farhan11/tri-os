; ---------------------------------------------------------------------------
; Port I/O. C++ has no way to express IN and OUT, so these are tiny wrappers.
; ---------------------------------------------------------------------------
bits 32
section .text

global outb
global inb
global outw
global inw

; void outb(uint16_t port, uint8_t value)
outb:
    mov edx, [esp + 4]
    mov eax, [esp + 8]
    out dx, al
    ret

; uint8_t inb(uint16_t port)
inb:
    mov edx, [esp + 4]
    xor eax, eax
    in al, dx
    ret

; void outw(uint16_t port, uint16_t value)
outw:
    mov edx, [esp + 4]
    mov eax, [esp + 8]
    out dx, ax
    ret

; uint16_t inw(uint16_t port)
inw:
    mov edx, [esp + 4]
    xor eax, eax
    in ax, dx
    ret
