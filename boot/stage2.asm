; ---------------------------------------------------------------------------
; TriOS stage 2.
; Collects what only the BIOS can tell us, loads the kernel, then switches the
; CPU from 16-bit real mode to 32-bit protected mode.
;
; KERNEL_SECTORS is passed by the Makefile, computed from the real kernel size.
; ---------------------------------------------------------------------------
bits 16
org 0x7E00

%ifndef KERNEL_SECTORS
    %error "KERNEL_SECTORS must be defined by the build"
%endif

BOOT_INFO      equ 0x0500           ; layout: magic, entry count, E820 entries
BOOT_MAGIC     equ 0x4F495254       ; the bytes "TRIO"
E820_ENTRIES   equ BOOT_INFO + 8
E820_SIZE      equ 24
E820_MAX       equ 32
KERNEL_LBA     equ 9                ; 1 sector of stage 1 + 8 of stage 2
KERNEL_TEMP    equ 0x10000          ; below 1 MB, reachable from real mode
KERNEL_FINAL   equ 0x100000         ; 1 MB, where the kernel is linked to run
CHUNK_SECTORS  equ 64               ; 32 KB per read never crosses a 64 KB segment
COM1           equ 0x3F8

stage2:
    mov [boot_drive], dl
    mov si, msg_start
    call print16

    call detect_memory
    call enable_a20
    call load_kernel

    ; --- Switch to protected mode -------------------------------------------
    cli                             ; BIOS interrupt handlers are 16-bit code
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1                       ; CR0.PE = protection enable
    mov cr0, eax
    jmp CODE_SEL:protected_mode     ; far jump reloads CS and flushes old code

; --- Memory map: INT 15h, EAX = E820h ---------------------------------------
; Each call returns one entry at ES:DI. EBX is the BIOS's position marker and
; becomes 0 after the last entry.
detect_memory:
    xor bp, bp                      ; number of entries stored
    xor ebx, ebx
    mov di, E820_ENTRIES
.next:
    mov eax, 0xE820
    mov edx, 0x534D4150             ; "SMAP"
    mov ecx, E820_SIZE
    mov dword [di + 20], 1          ; default when the BIOS returns only 20 bytes
    int 0x15
    jc .done
    cmp eax, 0x534D4150
    jne .done
    inc bp
    add di, E820_SIZE
    cmp bp, E820_MAX
    jae .done
    test ebx, ebx
    jnz .next
.done:
    test bp, bp
    jz .fail
    mov dword [BOOT_INFO], BOOT_MAGIC
    movzx eax, bp
    mov [BOOT_INFO + 4], eax
    ret
.fail:
    mov si, msg_memory_error
    jmp fatal16

; --- A20 line ---------------------------------------------------------------
; With A20 off, address bit 20 is forced to 0, so 1 MB aliases address 0.
enable_a20:
    call a20_is_on
    jnz .done
    mov ax, 0x2401                  ; ask the BIOS first
    int 0x15
    call a20_is_on
    jnz .done
    in al, 0x92                     ; then the "fast A20" chipset port
    or al, 2
    and al, 0xFE                    ; bit 0 would reset the machine
    out 0x92, al
    call a20_is_on
    jnz .done
    mov si, msg_a20_error
    jmp fatal16
.done:
    ret

; Returns ZF = 0 if A20 is on. FFFF:0510 is physical 0x100500, which aliases
; 0x000500 when A20 is off.
a20_is_on:
    push es
    mov ax, 0xFFFF
    mov es, ax
    mov byte [0x0500], 0x00
    mov byte [es:0x0510], 0xFF
    cmp byte [0x0500], 0xFF         ; equal means the write wrapped around
    mov byte [0x0500], 0x54         ; restore the first magic byte (MOV keeps flags)
    pop es
    ret

; --- Load the kernel to KERNEL_TEMP in 32 KB chunks -------------------------
load_kernel:
    mov cx, KERNEL_SECTORS
.next:
    mov ax, CHUNK_SECTORS
    cmp cx, ax
    jae .size_ok
    mov ax, cx                      ; last, shorter chunk
.size_ok:
    mov [packet_count], ax
    push cx
    mov si, disk_packet
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    pop cx
    jc .fail
    mov ax, [packet_count]          ; the BIOS stores the sectors actually read
    test ax, ax
    jz .fail
    sub cx, ax
    movzx eax, ax
    add [packet_lba], eax
    shl ax, 5                       ; sectors * 512 / 16 = paragraphs
    add [packet_segment], ax
    test cx, cx
    jnz .next
    ret
.fail:
    mov si, msg_disk_error
    jmp fatal16

; --- Real-mode output: screen and serial ------------------------------------
print16:
    lodsb
    test al, al
    jz .done
    mov dx, COM1
    out dx, al
    mov ah, 0x0E
    xor bx, bx
    int 0x10
    jmp print16
.done:
    ret

fatal16:
    call print16
.halt:
    cli
    hlt
    jmp .halt

; --- 32-bit code ------------------------------------------------------------
bits 32
protected_mode:
    mov ax, DATA_SEL                ; segment registers now hold GDT selectors
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x7C00

    mov esi, KERNEL_TEMP
    mov edi, KERNEL_FINAL
    mov ecx, KERNEL_SECTORS * 512 / 4
    cld
    rep movsd

    mov eax, KERNEL_FINAL
    jmp eax

; --- Global Descriptor Table: flat 4 GB code and data segments --------------
align 8
gdt:
    dq 0                            ; entry 0 must be null
gdt_code:
    dw 0xFFFF, 0x0000               ; limit 0-15, base 0-15
    db 0x00, 10011010b              ; base 16-23, present|ring 0|code|readable
    db 11001111b, 0x00              ; 4 KB units|32-bit|limit 16-19, base 24-31
gdt_data:
    dw 0xFFFF, 0x0000
    db 0x00, 10010010b              ; present|ring 0|data|writable
    db 11001111b, 0x00
gdt_end:

CODE_SEL equ gdt_code - gdt
DATA_SEL equ gdt_data - gdt

gdt_descriptor:
    dw gdt_end - gdt - 1
    dd gdt

; --- Data -------------------------------------------------------------------
boot_drive:       db 0
msg_start:        db "TriOS stage 2", 13, 10, 0
msg_memory_error: db "Error: no BIOS memory map", 13, 10, 0
msg_a20_error:    db "Error: cannot enable A20", 13, 10, 0
msg_disk_error:   db "Error: cannot read kernel", 13, 10, 0

align 4
disk_packet:
    db 16, 0
packet_count:
    dw 0
    dw 0x0000                       ; destination offset
packet_segment:
    dw KERNEL_TEMP >> 4             ; destination segment
packet_lba:
    dq KERNEL_LBA

times 8 * 512 - ($ - $$) db 0       ; pad to exactly 8 sectors
