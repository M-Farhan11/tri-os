; ---------------------------------------------------------------------------
; Paging control helpers, cdecl.
; ---------------------------------------------------------------------------
bits 32
section .text

global vmm_enable_paging
global vmm_switch_directory
global vmm_invlpg
global cpu_read_cr2
global cpu_read_cr3

; void vmm_enable_paging(uint32_t page_directory_phys)
vmm_enable_paging:
    mov eax, [esp + 4]
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80000000              ; CR0.PG = enable paging
    mov cr0, eax
    ret

; void vmm_switch_directory(uint32_t page_directory_phys)
vmm_switch_directory:
    mov eax, [esp + 4]
    mov cr3, eax
    ret

; void vmm_invlpg(uint32_t virt)
vmm_invlpg:
    mov eax, [esp + 4]
    invlpg [eax]
    ret

; uint32_t cpu_read_cr2()
cpu_read_cr2:
    mov eax, cr2
    ret

; uint32_t cpu_read_cr3()
cpu_read_cr3:
    mov eax, cr3
    ret
