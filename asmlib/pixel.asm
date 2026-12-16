; ---------------------------------------------------------------------------
; Pixel routines for the 32-bit framebuffer, cdecl. Every desktop frame is
; mostly rectangle fills, so these inner loops decide how fast the GUI draws.
; ---------------------------------------------------------------------------
bits 32
section .text

global asm_fill32
global asm_blend_row
global asm_glyph_blit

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

; void asm_glyph_blit(uint32_t* dst, uint32_t stride, const uint8_t glyph[8], uint32_t fg)
; Draws an 8x8 font glyph doubled vertically to 8x16 (every UI label). For each
; glyph row, SHL moves the next pixel's bit into the carry flag and JNC skips
; transparent pixels. The 8 columns are unrolled with a macro: a loop would spend
; more on its own compare-and-jump than on the pixels.
%macro GLYPH_PIXEL 1                ; %1 = column 0..7
    shl ebx, 1
    jnc %%skip
    mov [edi + %1 * 4], eax         ; this row
    mov [ebp + %1 * 4], eax         ; and the one below: 2x vertical scale
%%skip:
%endmacro

asm_glyph_blit:
    push ebp
    push ebx
    push esi
    push edi
    mov edi, [esp + 20]             ; dst: top-left pixel in the back buffer
    mov edx, [esp + 24]
    shl edx, 2                      ; stride in bytes (4 bytes per pixel)
    mov esi, [esp + 28]             ; glyph rows, MSB = leftmost pixel
    mov eax, [esp + 32]             ; fg
    mov ecx, 8                      ; glyph rows
.row:
    lea ebp, [edi + edx]            ; the row below: an address allows only one base + one index
    movzx ebx, byte [esi]
    inc esi
    test ebx, ebx
    jz .next_row                    ; blank row (common: glyph tops and bottoms)
    shl ebx, 24                     ; bit 7 to bit 31, so SHL sets CF for each pixel
    GLYPH_PIXEL 0
    GLYPH_PIXEL 1
    GLYPH_PIXEL 2
    GLYPH_PIXEL 3
    GLYPH_PIXEL 4
    GLYPH_PIXEL 5
    GLYPH_PIXEL 6
    GLYPH_PIXEL 7
.next_row:
    lea edi, [edi + edx * 2]        ; down two framebuffer rows
    dec ecx
    jnz .row
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
