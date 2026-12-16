; ---------------------------------------------------------------------------
; Signed 32-bit arithmetic, cdecl.
; Every function stores its result through a pointer and returns a status:
;   0 = ok, 1 = overflow, 2 = division by zero
; C++ cannot read the CPU flags, so checking OF is a natural job for Assembly.
; ---------------------------------------------------------------------------
bits 32
section .text

global asm_add
global asm_sub
global asm_mul
global asm_div

STATUS_OK          equ 0
STATUS_OVERFLOW    equ 1
STATUS_DIVIDE_ZERO equ 2

; int asm_add(int a, int b, int* result)
asm_add:
    mov edx, [esp + 4]
    add edx, [esp + 8]
    jmp store_result                ; JMP does not change the flags

; int asm_sub(int a, int b, int* result)
asm_sub:
    mov edx, [esp + 4]
    sub edx, [esp + 8]
    jmp store_result

; int asm_mul(int a, int b, int* result)
asm_mul:
    mov edx, [esp + 4]
    imul edx, [esp + 8]             ; sets OF if the product needs over 32 bits
    ; fall through

; EDX = result, OF = overflow, [esp+12] = result pointer
store_result:
    seto al                         ; AL = overflow flag, read before it changes
    movzx eax, al
    mov ecx, [esp + 12]
    mov [ecx], edx
    ret

; int asm_div(int a, int b, int* quotient, int* remainder)
; IDIV raises a CPU exception for a zero divisor and for -2^31 / -1, whose
; result does not fit. Both must be caught before dividing.
asm_div:
    mov eax, [esp + 4]
    mov ecx, [esp + 8]
    test ecx, ecx
    jz .divide_by_zero
    cmp ecx, -1
    jne .divide
    cmp eax, 0x80000000
    je .overflow
.divide:
    cdq                             ; sign-extend EAX into EDX:EAX
    idiv ecx                        ; EAX = quotient, EDX = remainder
    mov ecx, [esp + 12]
    mov [ecx], eax
    mov ecx, [esp + 16]
    mov [ecx], edx
    mov eax, STATUS_OK
    ret
.overflow:
    mov eax, STATUS_OVERFLOW
    ret
.divide_by_zero:
    mov eax, STATUS_DIVIDE_ZERO
    ret
