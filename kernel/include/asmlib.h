// Routines written in Assembly (asmlib/) and callable from C++ through cdecl.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum MathStatus : int { MATH_OK, MATH_OVERFLOW, MATH_DIVIDE_BY_ZERO };

struct CpuidResult {
    uint32_t eax, ebx, ecx, edx;
};

// The field order matches the offsets in asmlib/cpu.asm.
struct RegisterSnapshot {
    uint32_t eax, ebx, ecx, edx, esi, edi, ebp, esp;
    uint32_t eip, eflags, cr0, cs, ds, ss;
};

extern "C" {
// memory.asm
void* memcpy(void* dest, const void* src, size_t count);
void* memmove(void* dest, const void* src, size_t count);
void* memset(void* dest, int value, size_t count);
int memcmp(const void* a, const void* b, size_t count);
void fast_blit_rgba32(uint32_t* dst, const uint32_t* src, uint32_t dwords);

// string.asm
size_t strlen(const char* text);
int strcmp(const char* a, const char* b);
char* strcpy(char* dest, const char* src);

// math.asm
MathStatus asm_add(int a, int b, int* result);
MathStatus asm_sub(int a, int b, int* result);
MathStatus asm_mul(int a, int b, int* result);
MathStatus asm_div(int a, int b, int* quotient, int* remainder);

// cpu.asm
void asm_cpuid(uint32_t leaf, CpuidResult* out);
void asm_registers(RegisterSnapshot* out);
uint64_t asm_rdtsc();  // CPU clock cycles since reset (EDX:EAX)

// sha256.asm: one 64-byte block into the 8-word state (FIPS 180-4)
void asm_sha256_compress(uint32_t state[8], const uint8_t block[64]);

// pixel.asm
void asm_fill32(uint32_t* dst, uint32_t color, uint32_t count);  // REP STOSD
void asm_blend_row(uint32_t* dst, uint32_t color, uint32_t alpha, uint32_t count);
void asm_glyph_blit(uint32_t* dst, uint32_t stride, const uint8_t glyph[8], uint32_t fg);  // 8x8 -> 8x16
}
