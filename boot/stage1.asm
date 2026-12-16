; ---------------------------------------------------------------------------
; TriOS stage 1: the boot sector.
; The BIOS loads these 512 bytes at 0x7C00 in 16-bit real mode, with the boot
; drive number in DL. The only job here is to load stage 2 and jump to it.
; ---------------------------------------------------------------------------
bits 16
org 0x7C00

STAGE2_ADDR    equ 0x7E00
STAGE2_SECTORS equ 8                ; must match the padding in stage2.asm

start:
    jmp 0x0000:.set_cs              ; some BIOSes start at 07C0:0000; force CS = 0
.set_cs:
    cli                             ; no interrupts while SS:SP is half updated
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00                  ; stack grows down, away from this code
    sti
    cld

    mov [boot_drive], dl

    mov si, disk_packet
    mov ah, 0x42                    ; INT 13h extended read (LBA addressing)
    mov dl, [boot_drive]
    int 0x13
    jc disk_error                   ; the BIOS reports failure in the carry flag

    mov dl, [boot_drive]            ; stage 2 expects the drive in DL too
    jmp STAGE2_ADDR

disk_error:
    mov si, error_message
.next:
    lodsb                           ; AL = [SI], SI = SI + 1
    test al, al
    jz .halt
    mov ah, 0x0E                    ; BIOS teletype output
    xor bx, bx
    int 0x10
    jmp .next
.halt:
    cli
    hlt
    jmp .halt

boot_drive:    db 0
error_message: db "TriOS: cannot read stage 2", 0

align 4
disk_packet:
    db 16                           ; packet size
    db 0
    dw STAGE2_SECTORS               ; sectors to read
    dw STAGE2_ADDR, 0x0000          ; destination offset, segment
    dq 1                            ; first sector (LBA)

times 510 - ($ - $$) db 0           ; assembly fails if the code is too long
dw 0xAA55                           ; signature the BIOS looks for
