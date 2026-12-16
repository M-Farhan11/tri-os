// Commands that demonstrate the Assembly toolkit in asmlib/.
#include "asmlib.h"
#include "console.h"
#include "disasm.h"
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
    // Family 0xF and 6 add the extended fields (Intel SDM vol. 2, CPUID leaf 1 EAX).
    uint32_t family = r.eax >> 8 & 0xF, model = r.eax >> 4 & 0xF;
    if (family == 0xF) family += r.eax >> 20 & 0xFF;
    if (family == 0x6 || family >= 0xF) model |= (r.eax >> 16 & 0xF) << 4;
    kprintf("Family %u, model %u, stepping %u\n", family, model, r.eax & 0xF);
    bool hypervisor = (r.ecx & 1u << 31) != 0;  // set by every hypervisor, never by real silicon
    CpuidResult leaf1 = r;

    CpuidResult x;
    asm_cpuid(0x80000000u, &x);
    uint32_t max_ext = x.eax;
    if (max_ext >= 0x80000004u) {  // brand string: 48 ASCII bytes over three leaves
        char brand[49];
        for (uint32_t i = 0; i < 3; i++) {
            asm_cpuid(0x80000002u + i, &x);
            memcpy(brand + i * 16, &x, 16);  // EAX EBX ECX EDX, in that order
        }
        brand[48] = '\0';
        const char* b = brand;
        while (*b == ' ') b++;
        kprintf("Brand:    %s\n", b);
    }
    if (max_ext >= 0x80000006u) {
        asm_cpuid(0x80000006u, &x);
        kprintf("L2 cache: %u KB, %u-byte lines\n", x.ecx >> 16, x.ecx & 0xFF);
    }
    if (hypervisor) {
        asm_cpuid(0x40000000u, &x);  // hypervisor vendor in EBX ECX EDX
        char hv[13];
        memcpy(hv, &x.ebx, 4);
        memcpy(hv + 4, &x.ecx, 4);
        memcpy(hv + 8, &x.edx, 4);
        hv[12] = '\0';
        kprintf("Running under a hypervisor: %s\n", hv[0] ? hv : "(unnamed)");
    }
    r = leaf1;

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

// ---- disasm: read back the kernel's own machine code ----
extern "C" char __kernel_end[];

struct Routine { const char* name; const void* addr; };
const Routine routines[] = {
    {"memcpy", reinterpret_cast<const void*>(memcpy)}, {"memset", reinterpret_cast<const void*>(memset)},
    {"strlen", reinterpret_cast<const void*>(strlen)}, {"strcmp", reinterpret_cast<const void*>(strcmp)},
    {"asm_add", reinterpret_cast<const void*>(asm_add)}, {"asm_div", reinterpret_cast<const void*>(asm_div)},
    {"asm_cpuid", reinterpret_cast<const void*>(asm_cpuid)}, {"asm_rdtsc", reinterpret_cast<const void*>(asm_rdtsc)},
    {"asm_fill32", reinterpret_cast<const void*>(asm_fill32)},
    {"asm_blend_row", reinterpret_cast<const void*>(asm_blend_row)},
    {"asm_glyph_blit", reinterpret_cast<const void*>(asm_glyph_blit)},
    {"asm_sha256_compress", reinterpret_cast<const void*>(asm_sha256_compress)},
};

void cmd_disasm(const Args& args) {
    const char* want = args.values[1];
    uint32_t addr = 0, count = 0;
    bool by_name = false;
    for (const Routine& r : routines)
        if (strcmp(want, r.name) == 0) { addr = reinterpret_cast<uint32_t>(r.addr); by_name = true; }
    if (!by_name && !parse_u32(want, addr)) {
        kprintf("Unknown routine. Try:");
        for (const Routine& r : routines) kprintf(" %s", r.name);
        kprintf("\n");
        return;
    }
    if (args.count > 2 && (!parse_u32(args.values[2], count) || count == 0 || count > 64)) {
        kprintf("Count must be 1-64\n");
        return;
    }
    // Only the kernel image is known to be mapped; anything else could page-fault.
    uint32_t end = reinterpret_cast<uint32_t>(__kernel_end);
    if (addr < 0x100000u || addr >= end - 16) {
        kprintf("Address must be inside the kernel image (0x100000-0x%x)\n", end - 16);
        return;
    }
    // A named routine runs to its first RET; an address shows 16 instructions unless told.
    uint32_t limit = count ? count : by_name ? 64 : 16;
    for (uint32_t i = 0; i < limit && addr < end - 16; i++) {
        char text[64];
        const uint8_t* code = reinterpret_cast<const uint8_t*>(addr);
        int len = disasm_one(code, addr, text, sizeof(text));
        kprintf("%08x  ", addr);
        for (int b = 0; b < 7; b++) {
            if (b < len) kprintf("%02x", code[b]); else kprintf("  ");
        }
        kprintf("%s %s\n", len > 7 ? "+" : " ", text);
        addr += static_cast<uint32_t>(len);
        if (by_name && !count && code[0] == 0xC3) break;
    }
}

// ---- bench: the same job in Assembly and in plain C, timed in CPU cycles with RDTSC ----
uint32_t bench_a[16384], bench_b[16384];  // 64 KB each
char bench_text[4096];

// Plain C references. The volatile destination stops the compiler from turning the loops back
// into calls to our own Assembly routines, so the comparison stays honest.
void c_copy(uint32_t* dst, const uint32_t* src, uint32_t n) {
    volatile uint32_t* d = dst;
    for (uint32_t i = 0; i < n; i++) d[i] = src[i];
}

void c_fill(uint32_t* dst, uint32_t color, uint32_t n) {
    volatile uint32_t* d = dst;
    for (uint32_t i = 0; i < n; i++) d[i] = color;
}

void c_blend(uint32_t* dst, uint32_t color, uint32_t a, uint32_t n) {
    volatile uint32_t* d = dst;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = d[i];
        uint32_t rb = (((color & 0xFF00FFu) * a) + ((p & 0xFF00FFu) * (255u - a))) >> 8;
        uint32_t g = (((color & 0x00FF00u) * a) + ((p & 0x00FF00u) * (255u - a))) >> 8;
        d[i] = 0xFF000000u | (rb & 0xFF00FFu) | (g & 0x00FF00u);
    }
}

void c_glyph(uint32_t* dst, uint32_t stride, const uint8_t* g, uint32_t fg) {
    volatile uint32_t* d = dst;
    for (uint32_t row = 0; row < 8; row++)
        for (uint32_t col = 0; col < 8; col++)
            if (g[row] & (0x80u >> col)) d[row * 2 * stride + col] = d[(row * 2 + 1) * stride + col] = fg;
}

const uint8_t BENCH_GLYPH[8] = {0x18, 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x00};  // "A"

uint32_t c_strlen(const char* s) {
    const volatile char* p = s;
    uint32_t n = 0;
    while (p[n]) n++;
    return n;
}

using BenchFn = void (*)();
uint32_t cycles(BenchFn fn) {  // best of 5 runs, so an interrupt in one run does not count
    uint64_t best = ~0ull;
    for (int i = 0; i < 5; i++) {
        uint64_t t = asm_rdtsc();
        fn();
        uint64_t d = asm_rdtsc() - t;
        if (d < best) best = d;
    }
    return best > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(best);
}

void bench_row(const char* name, BenchFn asm_fn, BenchFn c_fn) {
    uint32_t a = cycles(asm_fn), c = cycles(c_fn);
    uint32_t tenth = 0;  // 32-bit only: the kernel has no libgcc for 64-bit division
    if (a >= 10) { tenth = (c % a) / (a / 10); if (tenth > 9) tenth = 9; }
    uint32_t x10 = a ? (c / a) * 10 + tenth : 0;
    kprintf("%-16s %10u %10u   %u.%ux\n", name, a, c, x10 / 10, x10 % 10);
}

void cmd_bench(const Args&) {
    for (uint32_t i = 0; i < 16384; i++) bench_b[i] = i * 2654435761u;
    for (int i = 0; i < 4095; i++) bench_text[i] = static_cast<char>('a' + i % 26);
    bench_text[4095] = '\0';
    kprintf("routine           asm cycles   C cycles   speed-up\n");
    bench_row("memcpy 64 KB", [] { memcpy(bench_a, bench_b, sizeof(bench_a)); },
              [] { c_copy(bench_a, bench_b, 16384); });
    bench_row("fill 64 KB", [] { asm_fill32(bench_a, 0xFF336699u, 16384); },
              [] { c_fill(bench_a, 0xFF336699u, 16384); });
    bench_row("blend 64 KB", [] { asm_blend_row(bench_a, 0xFF336699u, 96, 16384); },
              [] { c_blend(bench_a, 0xFF336699u, 96, 16384); });
    // Same input through both: the Assembly blend must match C bit for bit.
    for (uint32_t i = 0; i < 256; i++) bench_a[i] = bench_b[i] = i * 0x01030507u;
    asm_blend_row(bench_a, 0xFF80C040u, 77, 256);
    c_blend(bench_b, 0xFF80C040u, 77, 256);
    kprintf("blend check      %s\n", memcmp(bench_a, bench_b, 1024) == 0 ? "asm == C" : "MISMATCH");
    bench_row("256 glyphs", [] { for (uint32_t i = 0; i < 256; i++) asm_glyph_blit(bench_a + (i & 15) * 8, 128, BENCH_GLYPH, 0xFFFFFFFFu); },
              [] { for (uint32_t i = 0; i < 256; i++) c_glyph(bench_a + (i & 15) * 8, 128, BENCH_GLYPH, 0xFFFFFFFFu); });
    memset(bench_a, 0, 128 * 16 * 4);
    memset(bench_b, 0, 128 * 16 * 4);
    asm_glyph_blit(bench_a, 128, BENCH_GLYPH, 0xFFFFFFFFu);
    c_glyph(bench_b, 128, BENCH_GLYPH, 0xFFFFFFFFu);
    kprintf("glyph check      %s\n", memcmp(bench_a, bench_b, 128 * 16 * 4) == 0 ? "asm == C" : "MISMATCH");
    bench_row("strlen 4 KB", [] { volatile size_t n = strlen(bench_text); (void)n; },
              [] { volatile uint32_t n = c_strlen(bench_text); (void)n; });
}

const Command commands[] = {
    {"calc", "calc <a> <+ - * / %> <b>", "Signed 32-bit arithmetic in Assembly", 3, cmd_calc},
    {"cpuid", "cpuid", "Identify the processor", 0, cmd_cpuid},
    {"regs", "regs", "Show the CPU registers and flags", 0, cmd_regs},
    {"strlen", "strlen <text>", "Count characters with REPNE SCASB", 1, cmd_strlen},
    {"bench", "bench", "Time Assembly routines against plain C with RDTSC", 0, cmd_bench},
    {"disasm", "disasm <routine|0xaddr> [count]", "Disassemble kernel machine code", 1, cmd_disasm},
};
}  // namespace

const CommandGroup asm_commands = {"Assembly", commands, sizeof(commands) / sizeof(commands[0])};
