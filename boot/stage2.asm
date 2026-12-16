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
BAR_CELLS      equ 20               ; one cell = 5%
STEP_MICROS    equ 50000            ; pause per cell: the full bar takes 1 second

stage2:
    mov [boot_drive], dl
    call show_logo

    ; The bar moves only after the step before it has really finished.
    call detect_memory
    mov si, msg_memory
    mov al, BAR_CELLS * 25 / 100
    call show_progress
    call enable_a20
    mov si, msg_a20
    mov al, BAR_CELLS * 50 / 100
    call show_progress
    call load_kernel
    mov si, msg_kernel
    mov al, BAR_CELLS * 90 / 100
    call show_progress
    ; Drawn just before the switch, because BIOS output is impossible after it.
    mov si, msg_protected
    mov al, BAR_CELLS
    call show_progress

    mov ah, 0x01                    ; restore standard underline cursor before kernel
    mov cx, 0x0607
    int 0x10

    ; --- Switch to protected mode -------------------------------------------
    cli                             ; BIOS interrupt handlers are 16-bit code
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1                       ; CR0.PE = protection enable
    mov cr0, eax
    jmp CODE_SEL:protected_mode     ; far jump reloads CS and flushes old code

; --- Boot screen ------------------------------------------------------------
show_logo:
    mov ax, 0x0003                  ; set 80x25 text mode, which clears the screen
    int 0x10
    mov ah, 0x01                    ; hide blinking cursor while drawing splash
    mov cx, 0x2607
    int 0x10
    ; Teletype output keeps the color already in a cell, so color the logo's
    ; rows first by writing spaces with the wanted attribute.
    mov ax, 0x0920                  ; AH = 09h write character + color, AL = space
    mov bx, 0x000B                  ; page 0, light cyan on black
    mov cx, 80 * LOGO_ROWS
    int 0x10
    mov si, msg_logo
    jmp print16                     ; its RET returns to our caller

; Fills the bar one cell at a time up to AL cells, with the text at SI after it.
show_progress:
    cmp al, BAR_CELLS               ; guard against out-of-range cell targets
    jbe .target_ok
    mov al, BAR_CELLS
.target_ok:
    mov [bar_target], al
    mov [bar_message], si
.next:
    movzx bx, byte [bar_filled]
    cmp bl, [bar_target]
    jae .done
    mov byte [bar_cells + bx], '#'
    inc bx
    mov [bar_filled], bl

    mov al, 100 / BAR_CELLS
    mul bl                          ; AX = percent, at most 100
    aam                             ; AH = AL / 10, AL = AL % 10
    add al, '0'
    mov [bar_percent + 2], al
    mov al, ah
    aam                             ; AH = hundreds, AL = tens
    add al, '0'
    mov [bar_percent + 1], al
    test ah, ah
    jz .below_100
    mov byte [bar_percent], '1'
.below_100:
    mov si, bar_text                ; starts with 13, so it overwrites itself
    call print16
    mov si, [bar_message]
    call print16

    mov ah, 0x86                    ; BIOS wait: CX:DX microseconds
    mov cx, STEP_MICROS >> 16
    mov dx, STEP_MICROS & 0xFFFF
    int 0x15                        ; if unsupported, the bar is just faster
    jmp .next
.done:
    ret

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
; 0x000500 when A20 is off. Original bytes at both addresses are preserved.
a20_is_on:
    push es
    push bx
    mov ax, 0xFFFF
    mov es, ax
    mov bl, [0x0500]
    mov bh, [es:0x0510]
    mov byte [0x0500], 0x00
    mov byte [es:0x0510], 0xFF
    cmp byte [0x0500], 0xFF         ; equal means the write wrapped around
    mov [es:0x0510], bh             ; MOV preserves flags so ZF stays intact
    mov [0x0500], bl
    pop bx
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
    push ax
    mov cx, 4096                    ; bounded wait for UART transmitter ready
    mov dx, COM1 + 5
.wait_serial:
    in al, dx
    test al, 0x20
    jnz .serial_ready
    loop .wait_serial
.serial_ready:
    pop ax
    mov dx, COM1
    out dx, al
    mov ah, 0x0E
    xor bx, bx
    int 0x10
    jmp print16
.done:
    ret

fatal16:
    mov ah, 0x01                    ; restore visible cursor on fatal halt
    mov cx, 0x0607
    int 0x10
    mov ax, 0x0920                  ; tint error lines bright red on VGA
    mov bx, 0x000C
    mov cx, 80 * 3
    int 0x10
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

LOGO_ROWS equ 6
msg_logo:
    db 13, 10
    db "   _____     _  ___  ____", 13, 10
    db "  |_   _| __(_)/ _ \/ ___|", 13, 10
    db "    | || '__| | | | \___ \", 13, 10
    db "    | || |  | | |_| |___) |", 13, 10
    db "    |_||_|  |_|\___/|____/", 13, 10
    db 13, 10
    db "  TriOS stage 2  |  x86 Protected-Mode Bootloader", 13, 10
    db 13, 10, 0

bar_text:      db 13, "  ["
bar_cells:     times BAR_CELLS db '-'
               db "] "
bar_percent:   db "  0%  ", 0
bar_filled:    db 0                 ; cells drawn so far
bar_target:    db 0
bar_message:   dw 0
; All the same length, so a new one fully covers the one before.
msg_memory:    db "Memory map read       ", 0
msg_a20:       db "A20 line enabled      ", 0
msg_kernel:    db "Kernel loaded         ", 0
msg_protected: db "Entering 32-bit mode  ", 0

; These start on a new line, below the progress bar.
msg_memory_error: db 13, 10, "Error: no BIOS memory map", 13, 10, 0
msg_a20_error:    db 13, 10, "Error: cannot enable A20", 13, 10, 0
msg_disk_error:   db 13, 10, "Error: cannot read kernel", 13, 10, 0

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
