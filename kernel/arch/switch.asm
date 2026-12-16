; ---------------------------------------------------------------------------
; Context switch: the moment one task stops and another continues.
; ---------------------------------------------------------------------------
bits 32
section .text

global task_switch

; void task_switch(uint32_t* old_esp, uint32_t new_esp)
; Call with interrupts disabled.
;
; Saves the current task's stack pointer in *old_esp and continues on the stack
; at new_esp. Only EBX ESI EDI EBP are saved: cdecl says the caller has already
; saved EAX ECX EDX if it needs them. EIP needs no code either, because CALL
; pushed it on the old stack and RET takes it from the new one.
task_switch:
    mov eax, [esp + 4]              ; read both arguments while still on the old stack
    mov edx, [esp + 8]
    push ebx
    push esi
    push edi
    push ebp
    mov [eax], esp
    mov esp, edx                    ; from here on this is the other task
    pop ebp
    pop edi
    pop esi
    pop ebx
    ret                             ; returns to wherever that task called from
