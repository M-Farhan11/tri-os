// 32-bit x86 disassembler (kernel/shell/disasm.cpp), Intel syntax as NASM writes it.
#pragma once
#include <stdint.h>

// Decodes the instruction at code (which runs at addr, for jump targets) into text.
// Returns its length in bytes; unknown opcodes print as "db 0x.." and count as 1.
int disasm_one(const uint8_t* code, uint32_t addr, char* text, int cap);
