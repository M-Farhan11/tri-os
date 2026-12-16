; ---------------------------------------------------------------------------
; Memory routines, cdecl. The compiler also emits calls to these four names on
; its own (for example when copying a struct), so they must always be linked.
;
; cdecl frame after "push ebp / mov ebp, esp":
;   [ebp+8] first argument, [ebp+12] second, [ebp+16] third
; ---------------------------------------------------------------------------
bits 32
section .text

global memcpy
global memmove
global memset
global memcmp
global fast_fill_rect32
global fast_blit_rgba32

; void* memcpy(void* dest, const void* src, size_t count)
memcpy:
    push ebp
    mov ebp, esp
    push esi                        ; ESI and EDI belong to the caller
    push edi
    mov edi, [ebp + 8]
    mov esi, [ebp + 12]
    mov ecx, [ebp + 16]
    mov eax, edi                    ; return value = dest
    mov edx, ecx
    shr ecx, 2                      ; whole dwords first
    cld
    rep movsd
    mov ecx, edx
    and ecx, 3                      ; then the 0-3 leftover bytes
    rep movsb
    pop edi
    pop esi
    pop ebp
    ret

; void* memmove(void* dest, const void* src, size_t count)
; Like memcpy, but safe when the two areas overlap.
memmove:
    push ebp
    mov ebp, esp
    push esi
    push edi
    mov edi, [ebp + 8]
    mov esi, [ebp + 12]
    mov ecx, [ebp + 16]
    mov eax, edi
    cmp edi, esi
    jbe .forward
    ; dest is after src: copy from the end so src is read before overwritten
    lea edi, [edi + ecx - 1]
    lea esi, [esi + ecx - 1]
    std                             ; direction flag: string operations go down
    rep movsb
    cld                             ; compiled code relies on DF = 0
    jmp .done
.forward:
    cld
    rep movsb
.done:
    pop edi
    pop esi
    pop ebp
    ret

; void* memset(void* dest, int value, size_t count)
memset:
    push ebp
    mov ebp, esp
    push edi
    mov edi, [ebp + 8]
    movzx eax, byte [ebp + 12]
    imul eax, 0x01010101          ; replicate fill byte across all 4 lanes
    mov ecx, [ebp + 16]
    mov edx, ecx
    shr ecx, 2
    cld
    rep stosd
    mov ecx, edx
    and ecx, 3
    rep stosb
    mov eax, [ebp + 8]
    pop edi
    pop ebp
    ret

; void fast_fill_rect32(uint32_t* dst, uint32_t color, uint32_t dwords)
fast_fill_rect32:
    push ebp
    mov ebp, esp
    push edi
    mov edi, [ebp + 8]
    mov eax, [ebp + 12]
    mov ecx, [ebp + 16]
    cld
    rep stosd
    pop edi
    pop ebp
    ret

; void fast_blit_rgba32(uint32_t* dst, const uint32_t* src, uint32_t dwords)
fast_blit_rgba32:
    push ebp
    mov ebp, esp
    push esi
    push edi
    mov edi, [ebp + 8]
    mov esi, [ebp + 12]
    mov ecx, [ebp + 16]
    cld
    rep movsd
    pop edi
    pop esi
    pop ebp
    ret

; int memcmp(const void* a, const void* b, size_t count)
memcmp:
    push ebp
    mov ebp, esp
    push esi
    push edi
    mov esi, [ebp + 8]
    mov edi, [ebp + 12]
    mov ecx, [ebp + 16]
    xor eax, eax
    xor edx, edx
    jecxz .done
    cld
    repe cmpsb                      ; stops at the first difference
    mov al, [esi - 1]               ; the pointers are one past the last compare
    mov dl, [edi - 1]
    sub eax, edx
.done:
    pop edi
    pop esi
    pop ebp
    ret
