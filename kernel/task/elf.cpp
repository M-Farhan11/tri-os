#include "elf.h"
#include "asmlib.h"
#include "pmm.h"
#include "ramfs.h"
#include "task.h"
#include "vmm.h"

namespace {
struct [[gnu::packed]] Elf32Ehdr {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
};

struct [[gnu::packed]] Elf32Phdr {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
};

constexpr uint16_t ET_EXEC = 2;
constexpr uint16_t EM_386  = 3;
constexpr uint32_t PT_LOAD = 1;
constexpr uint32_t PF_W    = 2;
constexpr uint32_t MAX_SEG_BYTES = 256 * 1024;
}  // namespace

ElfStatus elf_exec(const char* filename, int* out_task_id) {
    const File* file = fs_find(filename);
    if (!file) return ElfStatus::NotFound;
    if (file->size < sizeof(Elf32Ehdr)) return ElfStatus::InvalidElf;

    const Elf32Ehdr* hdr = reinterpret_cast<const Elf32Ehdr*>(file->data);
    if (hdr->e_ident[0] != 0x7F || hdr->e_ident[1] != 'E' ||
        hdr->e_ident[2] != 'L' || hdr->e_ident[3] != 'F') {
        return ElfStatus::InvalidElf;
    }
    if (hdr->e_ident[4] != 1 || hdr->e_ident[5] != 1) return ElfStatus::InvalidElf;
    if (hdr->e_type != ET_EXEC || hdr->e_machine != EM_386) return ElfStatus::InvalidElf;
    if (hdr->e_phentsize != sizeof(Elf32Phdr) || hdr->e_phnum == 0 || hdr->e_phnum > 16) {
        return ElfStatus::InvalidElf;
    }
    if (hdr->e_phoff > file->size ||
        static_cast<uint32_t>(hdr->e_phnum) * sizeof(Elf32Phdr) > file->size - hdr->e_phoff) {
        return ElfStatus::InvalidElf;
    }
    if (hdr->e_entry < ELF_USER_BASE || hdr->e_entry >= ELF_USER_END) {
        return ElfStatus::InvalidElf;
    }

    const Elf32Phdr* phdrs = reinterpret_cast<const Elf32Phdr*>(file->data + hdr->e_phoff);
    bool has_load = false;
    bool entry_in_segment = false;
    for (uint16_t i = 0; i < hdr->e_phnum; i++) {
        const Elf32Phdr& ph = phdrs[i];
        if (ph.p_type != PT_LOAD) continue;
        has_load = true;
        if (ph.p_memsz == 0 || ph.p_memsz > MAX_SEG_BYTES) return ElfStatus::InvalidElf;
        if (ph.p_filesz > ph.p_memsz) return ElfStatus::InvalidElf;
        if (ph.p_offset > file->size || ph.p_filesz > file->size - ph.p_offset) {
            return ElfStatus::InvalidElf;
        }
        if (ph.p_vaddr < ELF_USER_BASE || ph.p_memsz > ELF_USER_END - ph.p_vaddr) {
            return ElfStatus::InvalidElf;
        }
        if (hdr->e_entry >= ph.p_vaddr && hdr->e_entry < ph.p_vaddr + ph.p_memsz) {
            entry_in_segment = true;
        }
    }
    if (!has_load || !entry_in_segment) return ElfStatus::InvalidElf;

    uint32_t pd_phys = vmm_create_user_directory();
    if (!pd_phys) return ElfStatus::OutOfMemory;

    for (uint16_t i = 0; i < hdr->e_phnum; i++) {
        const Elf32Phdr& ph = phdrs[i];
        if (ph.p_type != PT_LOAD) continue;

        uint32_t seg_start = ph.p_vaddr & ~0xFFFu;
        uint32_t seg_end = (ph.p_vaddr + ph.p_memsz + PAGE_SIZE - 1) & ~0xFFFu;
        uint32_t flags = PAGE_PRESENT | PAGE_USER | ((ph.p_flags & PF_W) ? PAGE_WRITE : 0);

        for (uint32_t page = seg_start; page < seg_end; page += PAGE_SIZE) {
            uint32_t frame = pmm_alloc();
            if (!frame) {
                vmm_destroy_user_directory(pd_phys, ELF_USER_BASE, ELF_USER_END);
                return ElfStatus::OutOfMemory;
            }
            memset(reinterpret_cast<void*>(frame), 0, PAGE_SIZE);

            // Copy overlapping slice from file->data into the freshly allocated frame.
            uint32_t page_end = page + PAGE_SIZE;
            uint32_t copy_lo = page > ph.p_vaddr ? page : ph.p_vaddr;
            uint32_t file_end_vaddr = ph.p_vaddr + ph.p_filesz;
            uint32_t copy_hi = page_end < file_end_vaddr ? page_end : file_end_vaddr;
            if (copy_hi > copy_lo) {
                uint32_t dst_off = copy_lo - page;
                uint32_t src_off = ph.p_offset + (copy_lo - ph.p_vaddr);
                memcpy(reinterpret_cast<uint8_t*>(frame) + dst_off,
                       file->data + src_off, copy_hi - copy_lo);
            }

            if (!vmm_map_in(pd_phys, page, frame, flags)) {
                pmm_free(frame);
                vmm_destroy_user_directory(pd_phys, ELF_USER_BASE, ELF_USER_END);
                return ElfStatus::OutOfMemory;
            }
        }
    }

    int id = task_start_user_elf(file->name, reinterpret_cast<void (*)()>(hdr->e_entry), pd_phys);
    if (id < 0) {
        vmm_destroy_user_directory(pd_phys, ELF_USER_BASE, ELF_USER_END);
        return ElfStatus::TooManyTasks;
    }
    if (out_task_id) *out_task_id = id;
    return ElfStatus::Ok;
}

const char* elf_message(ElfStatus status) {
    switch (status) {
        case ElfStatus::Ok: return "ok";
        case ElfStatus::NotFound: return "file not found";
        case ElfStatus::InvalidElf: return "not a valid i386 ELF32 executable";
        case ElfStatus::OutOfMemory: return "out of memory";
        case ElfStatus::TooManyTasks: return "too many tasks";
    }
    return "unknown error";
}
