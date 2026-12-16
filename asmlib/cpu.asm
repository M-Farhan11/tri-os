; ---------------------------------------------------------------------------
; CPU inspection, cdecl.
; ---------------------------------------------------------------------------
bits 32
section .text

global asm_cpuid
global asm_registers
global asm_rdtsc

; uint64_t asm_rdtsc(void)
; The time-stamp counter ticks once per CPU clock since reset. RDTSC already leaves the 64-bit
; count in EDX:EAX, which is exactly where cdecl returns a 64-bit value, so nothing else is needed.
asm_rdtsc:
    rdtsc
    ret

; void asm_cpuid(uint32_t leaf, CpuidResult* out)
asm_cpuid:
    push ebx                        ; CPUID overwrites EBX, which the caller owns
    push edi
    mov eax, [esp + 12]
    mov edi, [esp + 16]
    xor ecx, ecx                    ; sub-leaf 0
    cpuid
    mov [edi], eax
    mov [edi + 4], ebx
    mov [edi + 8], ecx
    mov [edi + 12], edx
    pop edi
    pop ebx
    ret

; void asm_registers(RegisterSnapshot* out)
; Records the registers as they are in the caller.
asm_registers:
    push eax                        ; needed as a pointer, so save it first
    mov eax, [esp + 8]
    mov [eax + 4], ebx
    mov [eax + 8], ecx
    mov [eax + 12], edx
    mov [eax + 16], esi
    mov [eax + 20], edi
    mov [eax + 24], ebp
    pop ecx                         ; the caller's EAX
    mov [eax], ecx
    lea ecx, [esp + 4]              ; ESP once this function has returned
    mov [eax + 28], ecx
    mov ecx, [esp]                  ; the return address is the caller's EIP
    mov [eax + 32], ecx
    pushfd                          ; EFLAGS can only be read through the stack
    pop dword [eax + 36]
    mov ecx, cr0
    mov [eax + 40], ecx
    xor ecx, ecx
    mov cx, cs
    mov [eax + 44], ecx
    mov cx, ds
    mov [eax + 48], ecx
    mov cx, ss
    mov [eax + 52], ecx
    ret
