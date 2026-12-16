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

// string.asm
size_t strlen(const char* text);
int strcmp(const char* a, const char* b);
char* strcpy(char* dest, const char* src);
}
