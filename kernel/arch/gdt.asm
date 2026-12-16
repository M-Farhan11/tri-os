; ---------------------------------------------------------------------------
; The kernel's own GDT. Stage 2 already loaded one, but it sits in low memory
; that the kernel does not own, so it is replaced here.
; ---------------------------------------------------------------------------
bits 32

global gdt_init

section .rodata
align 8
gdt:
    dq 0                            ; entry 0 must be null
    dq 0x00CF9A000000FFFF           ; 0x08: code, base 0, limit 4 GB, ring 0
    dq 0x00CF92000000FFFF           ; 0x10: data, base 0, limit 4 GB, ring 0
gdt_descriptor:
    dw $ - gdt - 1
    dd gdt

section .text
; void gdt_init()
gdt_init:
    lgdt [gdt_descriptor]
    jmp 0x08:.reload_cs             ; CS can only be changed by a far transfer
.reload_cs:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    ret
