#include "vmm.h"
#include "asmlib.h"
#include "cpu.h"
#include "panic.h"
#include "pmm.h"

extern "C" {
void vmm_enable_paging(uint32_t page_directory_phys);
void vmm_invlpg(uint32_t virt);
extern char __user_start[];
extern char __user_end[];
}

namespace {
alignas(PAGE_SIZE) uint32_t kernel_directory[1024];

uint32_t* ensure_table_in(uint32_t* pd, uint32_t pd_index, uint32_t table_flags) {
    uint32_t entry = pd[pd_index];
    if (entry & PAGE_PRESENT) {
        if (table_flags & PAGE_USER) pd[pd_index] |= PAGE_USER;
        return reinterpret_cast<uint32_t*>(entry & ~0xFFFu);
    }
    uint32_t table_phys = pmm_alloc();
    if (!table_phys) return nullptr;
    uint32_t* table = reinterpret_cast<uint32_t*>(table_phys);
    memset(table, 0, PAGE_SIZE);
    pd[pd_index] = table_phys | table_flags | PAGE_PRESENT;
    return table;
}
}  // namespace

void vmm_init(uint32_t max_identity_phys) {
    memset(kernel_directory, 0, sizeof(kernel_directory));
    uint32_t limit = (max_identity_phys + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    for (uint32_t addr = 0; addr < limit; addr += PAGE_SIZE) {
        if (!vmm_map(addr, addr, PAGE_PRESENT | PAGE_WRITE)) panic("VMM: out of memory");
    }
    uint32_t user_start = reinterpret_cast<uint32_t>(__user_start);
    uint32_t user_end = reinterpret_cast<uint32_t>(__user_end);
    for (uint32_t addr = user_start; addr < user_end; addr += PAGE_SIZE) {
        if (!vmm_map(addr, addr, PAGE_PRESENT | PAGE_USER)) panic("VMM: user map failed");
    }
    vmm_enable_paging(reinterpret_cast<uint32_t>(kernel_directory));
}

bool vmm_reserve_table(uint32_t virt, uint32_t flags) {
    InterruptLock lock;
    return ensure_table_in(kernel_directory, virt >> 22, (flags & PAGE_USER) | PAGE_WRITE) != nullptr;
}

bool vmm_map(uint32_t virt, uint32_t phys, uint32_t flags) {
    return vmm_map_in(vmm_directory_phys(), virt, phys, flags);
}

void vmm_unmap(uint32_t virt) {
    InterruptLock lock;
    uint32_t pd_index = virt >> 22;
    uint32_t pt_index = (virt >> 12) & 0x3FF;
    uint32_t entry = kernel_directory[pd_index];
    if (!(entry & PAGE_PRESENT)) return;
    uint32_t* table = reinterpret_cast<uint32_t*>(entry & ~0xFFFu);
    table[pt_index] = 0;
    vmm_invlpg(virt);
}

bool vmm_is_mapped(uint32_t virt) {
    InterruptLock lock;
    uint32_t pd_index = virt >> 22;
    uint32_t pt_index = (virt >> 12) & 0x3FF;
    uint32_t pde = kernel_directory[pd_index];
    if (!(pde & PAGE_PRESENT)) return false;
    uint32_t* table = reinterpret_cast<uint32_t*>(pde & ~0xFFFu);
    return (table[pt_index] & PAGE_PRESENT) != 0;
}

bool vmm_is_user_accessible(uint32_t virt, uint32_t len) {
    if (len == 0 || len - 1 > 0xFFFFFFFFu - virt) return false;
    InterruptLock lock;
    const uint32_t* active_pd = reinterpret_cast<const uint32_t*>(cpu_read_cr3());
    uint32_t page = virt & ~0xFFFu;
    uint32_t last_page = (virt + len - 1) & ~0xFFFu;
    for (;;) {
        uint32_t pde = active_pd[page >> 22];
        if ((pde & (PAGE_PRESENT | PAGE_USER)) != (PAGE_PRESENT | PAGE_USER)) return false;
        uint32_t* table = reinterpret_cast<uint32_t*>(pde & ~0xFFFu);
        uint32_t pte = table[(page >> 12) & 0x3FF];
        if ((pte & (PAGE_PRESENT | PAGE_USER)) != (PAGE_PRESENT | PAGE_USER)) return false;
        if (page == last_page) break;
        page += PAGE_SIZE;
    }
    return true;
}

uint32_t vmm_resolve(uint32_t virt) {
    InterruptLock lock;
    uint32_t pd_index = virt >> 22;
    uint32_t pt_index = (virt >> 12) & 0x3FF;
    uint32_t pde = kernel_directory[pd_index];
    if (!(pde & PAGE_PRESENT)) return 0;
    uint32_t* table = reinterpret_cast<uint32_t*>(pde & ~0xFFFu);
    uint32_t pte = table[pt_index];
    if (!(pte & PAGE_PRESENT)) return 0;
    return (pte & ~0xFFFu) | (virt & 0xFFFu);
}

uint32_t vmm_directory_phys() { return reinterpret_cast<uint32_t>(kernel_directory); }

uint32_t vmm_create_user_directory() {
    InterruptLock lock;
    uint32_t pd_phys = pmm_alloc();
    if (!pd_phys) return 0;
    memcpy(reinterpret_cast<void*>(pd_phys), kernel_directory, PAGE_SIZE);
    return pd_phys;
}

bool vmm_map_in(uint32_t pd_phys, uint32_t virt, uint32_t phys, uint32_t flags) {
    InterruptLock lock;
    uint32_t* pd = reinterpret_cast<uint32_t*>(pd_phys);
    uint32_t* table = ensure_table_in(pd, virt >> 22, (flags & PAGE_USER) | PAGE_WRITE);
    if (!table) return false;
    table[(virt >> 12) & 0x3FF] = (phys & ~0xFFFu) | (flags & 0xFFFu) | PAGE_PRESENT;
    if (cpu_read_cr3() == pd_phys) vmm_invlpg(virt);
    return true;
}

void vmm_destroy_user_directory(uint32_t pd_phys, uint32_t virt_start, uint32_t virt_end) {
    if (!pd_phys || pd_phys == vmm_directory_phys()) return;
    InterruptLock lock;
    uint32_t* pd = reinterpret_cast<uint32_t*>(pd_phys);
    uint32_t first_pd = virt_start >> 22;
    uint32_t last_pd = (virt_end - 1) >> 22;
    for (uint32_t pd_idx = first_pd; pd_idx <= last_pd; pd_idx++) {
        uint32_t pde = pd[pd_idx];
        if (!(pde & PAGE_PRESENT)) continue;
        // Skip page tables shared directly with kernel_directory.
        if (pde == kernel_directory[pd_idx]) continue;
        uint32_t pt_phys = pde & ~0xFFFu;
        uint32_t* table = reinterpret_cast<uint32_t*>(pt_phys);
        for (uint32_t pt_idx = 0; pt_idx < 1024; pt_idx++) {
            if (table[pt_idx] & PAGE_PRESENT) pmm_free(table[pt_idx] & ~0xFFFu);
        }
        pmm_free(pt_phys);
    }
    pmm_free(pd_phys);
}
