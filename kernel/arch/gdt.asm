; ---------------------------------------------------------------------------
; The kernel's own GDT and Task State Segment (TSS).
; Selectors:
;   0x08: kernel code (ring 0)    0x10: kernel data (ring 0)
;   0x18: user code   (ring 3)    0x20: user data   (ring 3)
;   0x28: 32-bit TSS
; ---------------------------------------------------------------------------
bits 32

global gdt_init
global tss_set_stack

section .bss
align 16
tss_entry:
    resb 104

section .data
align 8
gdt:
    dq 0                            ; 0x00: null
    dq 0x00CF9A000000FFFF           ; 0x08: kernel code, ring 0
    dq 0x00CF92000000FFFF           ; 0x10: kernel data, ring 0
    dq 0x00CFFA000000FFFF           ; 0x18: user code, ring 3
    dq 0x00CFF2000000FFFF           ; 0x20: user data, ring 3
gdt_tss:
    dw 103                          ; limit = sizeof(TSS) - 1
    dw 0                            ; base 0-15 (patched in gdt_init)
    db 0                            ; base 16-23
    db 10001001b                    ; present | ring 0 | available 32-bit TSS
    db 0                            ; granularity / limit 16-19
    db 0                            ; base 24-31
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt - 1
    dd gdt

section .text
; void gdt_init()
gdt_init:
    mov eax, tss_entry
    mov [gdt_tss + 2], ax
    shr eax, 16
    mov [gdt_tss + 4], al
    mov [gdt_tss + 7], ah

    mov dword [tss_entry + 8], 0x10 ; ss0 = kernel data selector
    mov word [tss_entry + 102], 104 ; iomap_base >= limit (no I/O permission bitmap)

    lgdt [gdt_descriptor]
    jmp 0x08:.reload_cs             ; CS can only be changed by a far transfer
.reload_cs:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    mov ax, 0x28
    ltr ax                          ; load task register
    ret

; void tss_set_stack(uint32_t esp0)
tss_set_stack:
    mov eax, [esp + 4]
    mov [tss_entry + 4], eax
    ret
