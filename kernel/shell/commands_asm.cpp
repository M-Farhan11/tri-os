// Commands that demonstrate the Assembly toolkit in asmlib/.
#include "asmlib.h"
#include "console.h"
#include "parse.h"
#include "shell.h"

namespace {
void cmd_calc(const Args& args) {
    int a, b;
    const char* op = args.values[2];
    if (args.count != 4 || strlen(op) != 1) {
        kprintf("Usage: calc <a> <+ - * / %%> <b>\n");
        return;
    }
    if (!parse_i32(args.values[1], a) || !parse_i32(args.values[3], b)) {
        kprintf("Not a 32-bit number. Use decimal or 0x hexadecimal.\n");
        return;
    }

    int result = 0, remainder = 0;
    MathStatus status;
    switch (*op) {
        case '+': status = asm_add(a, b, &result); break;
        case '-': status = asm_sub(a, b, &result); break;
        case '*': status = asm_mul(a, b, &result); break;
        case '/':
        case '%': status = asm_div(a, b, &result, &remainder); break;
        default: kprintf("Unknown operator: %s\n", op); return;
    }
    if (status == MATH_DIVIDE_BY_ZERO) {
        kprintf("Error: division by zero\n");
    } else if (status == MATH_OVERFLOW) {
        kprintf("Error: the result does not fit in 32 bits\n");
    } else {
        if (*op == '%') result = remainder;
        kprintf("%d (0x%08x)", result, static_cast<uint32_t>(result));
        if (*op == '/') kprintf(" remainder %d", remainder);
        kprintf("\n");
    }
}

void cmd_cpuid(const Args&) {
    CpuidResult r;
    asm_cpuid(0, &r);
    char vendor[13];  // the 12 letters come back in EBX, EDX, ECX order
    memcpy(vendor, &r.ebx, 4);
    memcpy(vendor + 4, &r.edx, 4);
    memcpy(vendor + 8, &r.ecx, 4);
    vendor[12] = '\0';
    kprintf("Vendor:   %s (highest leaf %u)\n", vendor, r.eax);

    asm_cpuid(1, &r);
    kprintf("Family %u, model %u, stepping %u\n", r.eax >> 8 & 0xF, r.eax >> 4 & 0xF, r.eax & 0xF);

    struct Feature { const char* name; bool present; };
    const Feature features[] = {
        {"fpu", (r.edx & 1u << 0) != 0},   {"tsc", (r.edx & 1u << 4) != 0},
        {"apic", (r.edx & 1u << 9) != 0},  {"mmx", (r.edx & 1u << 23) != 0},
        {"sse", (r.edx & 1u << 25) != 0},  {"sse2", (r.edx & 1u << 26) != 0},
        {"sse3", (r.ecx & 1u << 0) != 0},  {"avx", (r.ecx & 1u << 28) != 0},
    };
    kprintf("Features:");
    for (const Feature& feature : features) {
        if (feature.present) kprintf(" %s", feature.name);
    }
    kprintf("\n");
}

void cmd_regs(const Args&) {
    RegisterSnapshot r;
    asm_registers(&r);
    kprintf("eax=%08x ebx=%08x ecx=%08x edx=%08x\n", r.eax, r.ebx, r.ecx, r.edx);
    kprintf("esi=%08x edi=%08x ebp=%08x esp=%08x\n", r.esi, r.edi, r.ebp, r.esp);
    kprintf("eip=%08x cr0=%08x cs=%04x ds=%04x ss=%04x\n", r.eip, r.cr0, r.cs, r.ds, r.ss);
    kprintf("eflags=%08x  CF=%u ZF=%u SF=%u IF=%u DF=%u OF=%u\n", r.eflags, r.eflags & 1,
            r.eflags >> 6 & 1, r.eflags >> 7 & 1, r.eflags >> 9 & 1, r.eflags >> 10 & 1, r.eflags >> 11 & 1);
}

void cmd_strlen(const Args& args) { kprintf("%u\n", strlen(args.rest(1))); }

const Command commands[] = {
    {"calc", "calc <a> <+ - * / %> <b>", "Signed 32-bit arithmetic in Assembly", 3, cmd_calc},
    {"cpuid", "cpuid", "Identify the processor", 0, cmd_cpuid},
    {"regs", "regs", "Show the CPU registers and flags", 0, cmd_regs},
    {"strlen", "strlen <text>", "Count characters with REPNE SCASB", 1, cmd_strlen},
};
}  // namespace

const CommandGroup asm_commands = {"Assembly", commands, sizeof(commands) / sizeof(commands[0])};
