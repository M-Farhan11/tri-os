// Virtual memory manager: 32-bit 2-level x86 paging (4 KB pages).
#pragma once
#include <stdint.h>

constexpr uint32_t PAGE_PRESENT = 1u << 0;
constexpr uint32_t PAGE_WRITE   = 1u << 1;
constexpr uint32_t PAGE_USER    = 1u << 2;

void vmm_init(uint32_t max_identity_phys);
bool vmm_reserve_table(uint32_t virt, uint32_t flags = 0);
bool vmm_map(uint32_t virt, uint32_t phys, uint32_t flags);
void vmm_unmap(uint32_t virt);
bool vmm_is_mapped(uint32_t virt);
bool vmm_is_user_accessible(uint32_t virt, uint32_t len);
uint32_t vmm_resolve(uint32_t virt);  // physical address if mapped, else 0
uint32_t vmm_directory_phys();
uint32_t vmm_create_user_directory();
bool vmm_map_in(uint32_t pd_phys, uint32_t virt, uint32_t phys, uint32_t flags);
void vmm_destroy_user_directory(uint32_t pd_phys, uint32_t virt_start, uint32_t virt_end);
extern "C" void vmm_switch_directory(uint32_t pd_phys);
