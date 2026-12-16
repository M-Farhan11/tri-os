// Minimal ELF32 loader for Ring-3 user programs in 0x50000000..0x50400000.
#pragma once
#include <stdint.h>

constexpr uint32_t ELF_USER_BASE = 0x50000000;
constexpr uint32_t ELF_USER_END  = 0x50400000;  // 4 MB isolated virtual slot

enum class ElfStatus { Ok, NotFound, InvalidElf, OutOfMemory, TooManyTasks };

ElfStatus elf_exec(const char* filename, int* out_task_id);
const char* elf_message(ElfStatus status);
