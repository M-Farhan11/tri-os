; ---------------------------------------------------------------------------
; String routines, cdecl. Strings end with a zero byte, as in C.
; These use no frame pointer: arguments are read straight from ESP.
; ---------------------------------------------------------------------------
bits 32
section .text

global strlen
global strcmp
global strcpy

; size_t strlen(const char* text)
strlen:
    push edi
    mov edi, [esp + 8]              ; +4 return address, +4 saved EDI
    xor eax, eax                    ; AL = 0 is the byte to look for
    mov ecx, -1                     ; no length limit
    cld
    repne scasb                     ; ECX drops by 1 per byte, terminator included
    not ecx                         ; -1 - ECX = bytes scanned
    lea eax, [ecx - 1]              ; do not count the terminator
    pop edi
    ret

; int strcmp(const char* a, const char* b)
; Returns 0 if equal, negative if a < b, positive if a > b.
strcmp:
    mov ecx, [esp + 4]
    mov edx, [esp + 8]
.next:
    movzx eax, byte [ecx]
    cmp al, [edx]
    jne .different
    inc ecx
    inc edx
    test al, al
    jnz .next
    xor eax, eax                    ; both strings ended together
    ret
.different:
    movzx edx, byte [edx]
    sub eax, edx
    ret

; char* strcpy(char* dest, const char* src)
; The caller must make sure dest is large enough.
strcpy:
    push esi
    push edi
    mov edi, [esp + 12]
    mov esi, [esp + 16]
    cld
.next:
    lodsb
    stosb
    test al, al                     ; stop after the terminator is copied
    jnz .next
    mov eax, [esp + 12]
    pop edi
    pop esi
    ret
