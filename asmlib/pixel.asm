; ---------------------------------------------------------------------------
; Pixel routines for the 32-bit framebuffer, cdecl. Every desktop frame is
; mostly rectangle fills, so these inner loops decide how fast the GUI draws.
; ---------------------------------------------------------------------------
bits 32
section .text

global asm_fill32
global asm_blend_row

; void asm_fill32(uint32_t* dst, uint32_t color, uint32_t count)
; REP STOSD stores EAX at [EDI] and advances EDI by 4, ECX times: one
; instruction fills a whole row of pixels, which the CPU runs as a fast string
; operation instead of a compare-and-branch per pixel.
asm_fill32:
    push edi                        ; EDI belongs to the caller
    mov edi, [esp + 8]              ; dst
    mov eax, [esp + 12]             ; color (0xAARRGGBB)
    mov ecx, [esp + 16]             ; count in pixels, not bytes
    cld                             ; DF=0: walk forwards through memory
    rep stosd
    pop edi
    ret

; void asm_blend_row(uint32_t* dst, uint32_t color, uint32_t alpha, uint32_t count)
; out = (color * alpha + dst * (255 - alpha)) / 256 per channel, for translucent
; panels and shadows. Red and blue sit 16 bits apart, so one 32-bit multiply
; blends both at once (each product fits in 16 bits: 255 * 255 = 0xFE01);
; green gets a second multiply. The colour's share is the same for every
; pixel, so it is computed once before the loop.
asm_blend_row:
    push ebp                        ; all four are callee-saved in cdecl
    push ebx
    push esi
    push edi
    mov edi, [esp + 20]             ; dst
    mov eax, [esp + 24]             ; color
    mov ebx, [esp + 28]             ; alpha 0..255
    mov ecx, [esp + 32]             ; count
    test ecx, ecx
    jz .done
    mov esi, eax
    and esi, 0x00FF00FF
    imul esi, ebx                   ; ESI = color red|blue * alpha
    mov ebp, eax
    and ebp, 0x0000FF00
    imul ebp, ebx                   ; EBP = color green * alpha
    neg ebx
    add ebx, 255                    ; EBX = 255 - alpha, the background's share
    cld
.pixel:
    mov eax, [edi]
    mov edx, eax
    and eax, 0x00FF00FF
    imul eax, ebx
    add eax, esi
    shr eax, 8                      ; divide by 256 (close enough to 255, no DIV)
    and eax, 0x00FF00FF
    and edx, 0x0000FF00
    imul edx, ebx
    add edx, ebp
    shr edx, 8
    and edx, 0x0000FF00
    or eax, edx
    or eax, 0xFF000000              ; framebuffer pixels stay opaque
    stosd                           ; [EDI] = EAX, EDI += 4
    dec ecx
    jnz .pixel
.done:
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
