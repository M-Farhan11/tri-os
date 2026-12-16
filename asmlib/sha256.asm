; ---------------------------------------------------------------------------
; SHA-256 compression function (FIPS 180-4, section 6.2.2), cdecl.
; Hashes one 64-byte block into the 8-word state. Password hashing (PBKDF2),
; HMAC, the CSPRNG, measured boot and file-integrity checks all run through
; this loop, so it is the hottest code in the security subsystem.
;
; void asm_sha256_compress(uint32_t state[8], const uint8_t block[64])
;
; Stack frame after the prologue:
;   [esp +   0 .. 255]  W[0..63]   message schedule
;   [esp + 256 .. 287]  a..h       working variables
; ---------------------------------------------------------------------------
bits 32

section .rodata
align 4
K:  dd 0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5
    dd 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174
    dd 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da
    dd 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967
    dd 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85
    dd 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070
    dd 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3
    dd 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2

section .text
global asm_sha256_compress

%define W(r)  [esp + (r) * 4]            ; W[r], r is a register index
%define VA    dword [esp + 256]
%define VB    dword [esp + 260]
%define VC    dword [esp + 264]
%define VD    dword [esp + 268]
%define VE    dword [esp + 272]
%define VF    dword [esp + 276]
%define VG    dword [esp + 280]
%define VH    dword [esp + 284]

asm_sha256_compress:
    push ebp
    mov ebp, esp                    ; [ebp+8] state, [ebp+12] block
    push ebx
    push esi
    push edi
    sub esp, 288
    cld

    ; W[0..15]: the block as big-endian words. x86 is little-endian, so BSWAP
    ; reverses each word's bytes in one instruction instead of four shifts.
    mov esi, [ebp + 12]
    xor ecx, ecx
.load:
    mov eax, [esi + ecx * 4]
    bswap eax
    mov W(ecx), eax
    inc ecx
    cmp ecx, 16
    jb .load

    ; W[16..63] = W[i-16] + s0(W[i-15]) + W[i-7] + s1(W[i-2])
    ; ROR is the rotate the spec writes as ROTR; SHR is its plain shift.
.schedule:
    mov eax, [esp + ecx * 4 - 60]   ; W[i-15]
    mov edx, eax
    mov ebx, eax
    ror eax, 7
    ror ebx, 18
    xor eax, ebx
    shr edx, 3
    xor eax, edx                    ; s0
    mov edx, [esp + ecx * 4 - 8]    ; W[i-2]
    mov ebx, edx
    mov edi, edx
    ror edx, 17
    ror edi, 19
    xor edx, edi
    shr ebx, 10
    xor edx, ebx                    ; s1
    add eax, edx
    add eax, [esp + ecx * 4 - 64]   ; W[i-16]
    add eax, [esp + ecx * 4 - 28]   ; W[i-7]
    mov W(ecx), eax
    inc ecx
    cmp ecx, 64
    jb .schedule

    ; a..h = state
    mov esi, [ebp + 8]
    lea edi, [esp + 256]
    mov ecx, 8
    rep movsd

    xor ecx, ecx
.round:
    ; T1 = h + S1(e) + Ch(e,f,g) + K[i] + W[i]
    mov eax, VE
    mov ebx, eax
    mov edx, eax
    ror ebx, 6
    ror edx, 11
    xor ebx, edx
    ror edx, 14                     ; 11 + 14 = 25
    xor ebx, edx                    ; EBX = S1(e)
    mov edx, eax
    and edx, VF
    not eax
    and eax, VG
    xor edx, eax                    ; EDX = Ch(e,f,g) = (e AND f) XOR (NOT e AND g)
    add ebx, edx
    add ebx, VH
    add ebx, [K + ecx * 4]
    add ebx, W(ecx)                 ; EBX = T1

    ; T2 = S0(a) + Maj(a,b,c)
    mov eax, VA
    mov edx, eax
    mov edi, eax
    ror edx, 2
    ror edi, 13
    xor edx, edi
    ror edi, 9                      ; 13 + 9 = 22
    xor edx, edi                    ; EDX = S0(a)
    mov edi, VB
    mov esi, eax
    or esi, edi
    and esi, VC
    and edi, eax
    or edi, esi                     ; EDI = Maj = (a AND b) OR (c AND (a OR b)), one op fewer
    add edx, edi                    ; EDX = T2

    ; h=g g=f f=e e=d+T1 d=c c=b b=a a=T1+T2
    mov eax, VG
    mov VH, eax
    mov eax, VF
    mov VG, eax
    mov eax, VE
    mov VF, eax
    mov eax, VD
    add eax, ebx
    mov VE, eax
    mov eax, VC
    mov VD, eax
    mov eax, VB
    mov VC, eax
    mov eax, VA
    mov VB, eax
    lea eax, [ebx + edx]
    mov VA, eax
    inc ecx
    cmp ecx, 64
    jb .round

    ; state += a..h
    mov esi, [ebp + 8]
    xor ecx, ecx
.add:
    mov eax, [esp + 256 + ecx * 4]
    add [esi + ecx * 4], eax
    inc ecx
    cmp ecx, 8
    jb .add

    add esp, 288
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
