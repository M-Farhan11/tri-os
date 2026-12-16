// Routines written in Assembly (asmlib/) and callable from C++ through cdecl.
#pragma once
#include <stddef.h>
#include <stdint.h>

extern "C" {
// memory.asm
void* memcpy(void* dest, const void* src, size_t count);
void* memmove(void* dest, const void* src, size_t count);
void* memset(void* dest, int value, size_t count);
int memcmp(const void* a, const void* b, size_t count);
}
