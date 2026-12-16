; ---------------------------------------------------------------------------
; Pixel routines for the 32-bit framebuffer, cdecl. Every desktop frame is
; mostly rectangle fills, so these inner loops decide how fast the GUI draws.
; ---------------------------------------------------------------------------
bits 32
section .text

global asm_fill32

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
