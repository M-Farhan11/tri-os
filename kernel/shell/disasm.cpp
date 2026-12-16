// A small 32-bit x86 disassembler, enough to read back the kernel's own Assembly and most of
// the compiler's output: ALU ops, MOV/LEA/MOVZX, push/pop, shifts, jumps and calls, string ops
// with REP, CMOVcc, and the system instructions TriOS uses (CPUID, RDTSC, BSWAP, CR moves, LGDT, IN/OUT).
// Opcode map: Intel SDM volume 2, appendix A. Anything else prints as "db 0x..".
#include "disasm.h"

namespace {
const char* const R32[8] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
const char* const R16[8] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
const char* const R8[8] = {"al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"};
const char* const ALU[8] = {"add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"};
const char* const SHIFT[8] = {"rol", "ror", "rcl", "rcr", "shl", "shr", "sal", "sar"};
const char* const GRP3[8] = {"test", "test", "not", "neg", "mul", "imul", "div", "idiv"};
const char* const CC[16] = {"o", "no", "b", "ae", "e", "ne", "be", "a", "s", "ns", "p", "np", "l", "ge", "le", "g"};

struct Out {
    char* s;
    int p, cap;
    void put(const char* t) {
        while (*t && p < cap - 1) s[p++] = *t++;
        s[p] = '\0';
    }
    void hex(uint32_t v) {
        char b[11] = "0x";
        int n = 2;
        for (int sh = 28; sh >= 0; sh -= 4)
            if ((v >> sh) || sh == 0 || n > 2) b[n++] = "0123456789abcdef"[(v >> sh) & 0xF];
        b[n] = '\0';
        put(b);
    }
    void signed_hex(int32_t v) {  // "+0x8" / "-0x4", as NASM writes displacements
        put(v < 0 ? "-" : "+");
        hex(v < 0 ? 0u - static_cast<uint32_t>(v) : static_cast<uint32_t>(v));
    }
};

uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint32_t rd16(const uint8_t* p) { return p[0] | p[1] << 8; }

// Writes the r/m operand of a ModRM byte at p. size ("byte "/"dword ") is printed for memory
// operands whose width no register gives away. Returns bytes used: ModRM + SIB + displacement.
int modrm(const uint8_t* p, Out& o, const char* const* regs, const char* size) {
    int mod = p[0] >> 6, rm = p[0] & 7, n = 1;
    if (mod == 3) {
        o.put(regs[rm]);
        return 1;
    }
    if (size) o.put(size);
    o.put("[");
    if (rm == 4) {  // SIB byte: base + index * scale
        int sib = p[1], base = sib & 7, idx = sib >> 3 & 7, scale = sib >> 6;
        n = 2;
        bool any = false;
        if (!(base == 5 && mod == 0)) { o.put(R32[base]); any = true; }
        if (idx != 4) {  // index 4 means "none"
            if (any) o.put("+");
            o.put(R32[idx]);
            if (scale) { const char m[3] = {'*', static_cast<char>('0' + (1 << scale)), 0}; o.put(m); }
            any = true;
        }
        if (base == 5 && mod == 0) {
            if (any) o.signed_hex(static_cast<int32_t>(rd32(p + n)));
            else o.hex(rd32(p + n));
            n += 4;
        }
    } else if (rm == 5 && mod == 0) {  // absolute [disp32]
        o.hex(rd32(p + 1));
        n = 5;
    } else {
        o.put(R32[rm]);
    }
    if (mod == 1) { o.signed_hex(static_cast<int8_t>(p[n])); n += 1; }
    if (mod == 2) { o.signed_hex(static_cast<int32_t>(rd32(p + n))); n += 4; }
    o.put("]");
    return n;
}
}  // namespace

int disasm_one(const uint8_t* code, uint32_t addr, char* text, int cap) {
    Out o{text, 0, cap};
    text[0] = '\0';
    const uint8_t* p = code;
    bool o16 = false;
    for (;; p++) {  // prefixes
        if (*p == 0x66) o16 = true;
        else if (*p == 0xF3) o.put("rep ");
        else if (*p == 0xF2) o.put("repne ");
        else if (*p == 0xF0) o.put("lock ");
        else break;
        if (p - code >= 3) break;
    }
    const char* const* RV = o16 ? R16 : R32;  // the operand-size prefix turns 32-bit forms into 16-bit
    const char* vsize = o16 ? "word " : "dword ";
    uint8_t op = *p++;
    auto imm_v = [&]() { uint32_t v = o16 ? rd16(p) : rd32(p); p += o16 ? 2 : 4; o.hex(v); };
    auto rel = [&](int32_t d) { o.hex(addr + static_cast<uint32_t>(p - code) + static_cast<uint32_t>(d)); };
    int reg = *p >> 3 & 7;  // ModRM reg field, when the opcode has one

    if (op < 0x40 && (op & 7) < 6) {  // the eight ALU ops in their six forms
        o.put(ALU[op >> 3]); o.put(" ");
        switch (op & 7) {
            case 0: p += modrm(p, o, R8, nullptr); o.put(", "); o.put(R8[reg]); break;
            case 1: p += modrm(p, o, RV, nullptr); o.put(", "); o.put(RV[reg]); break;
            case 2: o.put(R8[reg]); o.put(", "); p += modrm(p, o, R8, nullptr); break;
            case 3: o.put(RV[reg]); o.put(", "); p += modrm(p, o, RV, nullptr); break;
            case 4: o.put("al, "); o.hex(*p++); break;
            default: o.put(RV[0]); o.put(", "); imm_v(); break;
        }
    } else if (op >= 0x40 && op <= 0x5F) {  // inc/dec/push/pop r32: register in the low 3 bits
        const char* const names[4] = {"inc ", "dec ", "push ", "pop "};
        o.put(names[(op - 0x40) >> 3]); o.put(RV[op & 7]);
    } else if (op >= 0x70 && op <= 0x7F) {
        o.put("j"); o.put(CC[op & 0xF]); o.put(" ");
        int8_t d = static_cast<int8_t>(*p++);
        rel(d);
    } else if (op >= 0x80 && op <= 0x83 && op != 0x82) {  // ALU r/m, imm
        o.put(ALU[reg]); o.put(" ");
        p += modrm(p, o, op == 0x80 ? R8 : RV, op == 0x80 ? "byte " : vsize);
        o.put(", ");
        if (op == 0x81) imm_v();
        else if (op == 0x83) { int8_t v = static_cast<int8_t>(*p++); if (v < 0) { o.put("-"); o.hex(0u - static_cast<uint32_t>(v)); } else o.hex(static_cast<uint32_t>(v)); }
        else o.hex(*p++);
    } else if (op >= 0x84 && op <= 0x8B) {  // test, xchg, mov between register and r/m
        const char* m = op <= 0x85 ? "test " : op <= 0x87 ? "xchg " : "mov ";
        bool byte = !(op & 1), to_reg = op >= 0x8A;
        const char* const* R = byte ? R8 : RV;
        o.put(m);
        if (to_reg) { o.put(R[reg]); o.put(", "); p += modrm(p, o, R, nullptr); }
        else { p += modrm(p, o, R, nullptr); o.put(", "); o.put(R[reg]); }
    } else if (op == 0x8D) {
        o.put("lea "); o.put(RV[reg]); o.put(", "); p += modrm(p, o, RV, nullptr);
    } else if (op >= 0xB0 && op <= 0xBF) {  // mov reg, imm
        o.put("mov ");
        if (op < 0xB8) { o.put(R8[op & 7]); o.put(", "); o.hex(*p++); }
        else { o.put(RV[op & 7]); o.put(", "); imm_v(); }
    } else if (op == 0xC0 || op == 0xC1 || (op >= 0xD0 && op <= 0xD3)) {  // shifts and rotates
        bool byte = !(op & 1);
        o.put(SHIFT[reg]); o.put(" ");
        p += modrm(p, o, byte ? R8 : RV, byte ? "byte " : vsize);
        if (op <= 0xC1) { o.put(", "); o.hex(*p++); }
        else if (op >= 0xD2) o.put(", cl");
        else o.put(", 1");
    } else if (op == 0xC6 || op == 0xC7) {
        o.put("mov ");
        p += modrm(p, o, op == 0xC6 ? R8 : RV, op == 0xC6 ? "byte " : vsize);
        o.put(", ");
        if (op == 0xC6) o.hex(*p++); else imm_v();
    } else if (op == 0xF6 || op == 0xF7) {
        o.put(GRP3[reg]); o.put(" ");
        p += modrm(p, o, op == 0xF6 ? R8 : RV, op == 0xF6 ? "byte " : vsize);
        if (reg < 2) { o.put(", "); if (op == 0xF6) o.hex(*p++); else imm_v(); }
    } else if (op == 0xFE || op == 0xFF) {
        const char* const names[8] = {"inc", "dec", "call", "call far", "jmp", "jmp far", "push", nullptr};
        if (!names[reg] || (op == 0xFE && reg > 1)) { o.p = 0; o.put("db "); o.hex(op); return static_cast<int>(p - code); }
        o.put(names[reg]); o.put(" ");
        p += modrm(p, o, op == 0xFE ? R8 : RV, op == 0xFE ? "byte " : vsize);
    } else if (op == 0x69 || op == 0x6B) {
        o.put("imul "); o.put(RV[reg]); o.put(", "); p += modrm(p, o, RV, nullptr); o.put(", ");
        if (op == 0x69) imm_v(); else o.hex(*p++);
    } else if (op == 0xE8 || op == 0xE9) {
        o.put(op == 0xE8 ? "call " : "jmp ");
        int32_t d = static_cast<int32_t>(rd32(p)); p += 4;
        rel(d);
    } else if (op == 0xEB) {
        o.put("jmp "); int8_t d = static_cast<int8_t>(*p++); rel(d);
    } else if (op == 0x68) {
        o.put("push "); o.hex(rd32(p)); p += 4;
    } else if (op == 0x6A) {
        o.put("push "); o.hex(*p++);
    } else if (op == 0xCD) {
        o.put("int "); o.hex(*p++);
    } else if (op == 0xC2) {
        o.put("ret "); o.hex(rd16(p)); p += 2;
    } else if (op == 0xA8) {
        o.put("test al, "); o.hex(*p++);
    } else if (op == 0xA9) {
        o.put("test "); o.put(RV[0]); o.put(", "); imm_v();
    } else if (op >= 0x91 && op <= 0x97) {
        o.put("xchg "); o.put(RV[0]); o.put(", "); o.put(RV[op & 7]);
    } else if (op == 0xE4 || op == 0xE6) {
        if (op == 0xE4) { o.put("in al, "); o.hex(*p++); } else { o.put("out "); o.hex(*p++); o.put(", al"); }
    } else if (op == 0x0F) {
        uint8_t op2 = *p++;
        reg = *p >> 3 & 7;
        if (op2 >= 0x80 && op2 <= 0x8F) {
            o.put("j"); o.put(CC[op2 & 0xF]); o.put(" ");
            int32_t d = static_cast<int32_t>(rd32(p)); p += 4;
            rel(d);
        } else if (op2 >= 0x40 && op2 <= 0x4F) {  // CMOVcc: the compiler's branch-free if
            o.put("cmov"); o.put(CC[op2 & 0xF]); o.put(" "); o.put(RV[reg]); o.put(", ");
            p += modrm(p, o, RV, nullptr);
        } else if (op2 >= 0x90 && op2 <= 0x9F) {
            o.put("set"); o.put(CC[op2 & 0xF]); o.put(" "); p += modrm(p, o, R8, "byte ");
        } else if (op2 >= 0xC8 && op2 <= 0xCF) {
            o.put("bswap "); o.put(R32[op2 & 7]);
        } else if (op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF) {
            o.put(op2 < 0xBE ? "movzx " : "movsx "); o.put(RV[reg]); o.put(", ");
            p += (op2 & 1) ? modrm(p, o, R16, "word ") : modrm(p, o, R8, "byte ");
        } else if (op2 == 0xAF) {
            o.put("imul "); o.put(RV[reg]); o.put(", "); p += modrm(p, o, RV, nullptr);
        } else if (op2 == 0x20 || op2 == 0x22) {  // mov to/from control registers
            const char cr[4] = {'c', 'r', static_cast<char>('0' + reg), 0};
            o.put("mov ");
            if (op2 == 0x20) { o.put(R32[*p & 7]); o.put(", "); o.put(cr); }
            else { o.put(cr); o.put(", "); o.put(R32[*p & 7]); }
            p++;
        } else if (op2 == 0x01 && reg != 4 && reg != 5 && reg != 6 && (*p >> 6) != 3) {
            const char* const names[8] = {"sgdt ", "sidt ", "lgdt ", "lidt ", "", "", "", "invlpg "};
            o.put(names[reg]); p += modrm(p, o, R32, nullptr);
        } else if (op2 == 0xA2 || op2 == 0x31 || op2 == 0x0B) {
            o.put(op2 == 0xA2 ? "cpuid" : op2 == 0x31 ? "rdtsc" : "ud2");
        } else {
            o.put("db 0x0f, "); o.hex(op2);
        }
    } else {
        struct Simple { uint8_t op; const char* name; };
        static const Simple simple[] = {
            {0x90, "nop"}, {0x98, "cwde"}, {0x99, "cdq"}, {0x9C, "pushfd"}, {0x9D, "popfd"},
            {0x60, "pushad"}, {0x61, "popad"}, {0xC3, "ret"}, {0xC9, "leave"}, {0xCC, "int3"},
            {0xCF, "iretd"}, {0xF4, "hlt"}, {0xF5, "cmc"}, {0xF8, "clc"}, {0xF9, "stc"},
            {0xFA, "cli"}, {0xFB, "sti"}, {0xFC, "cld"}, {0xFD, "std"}, {0xEC, "in al, dx"},
            {0xED, "in eax, dx"}, {0xEE, "out dx, al"}, {0xEF, "out dx, eax"},
            {0xA4, "movsb"}, {0xA5, "movsd"}, {0xAA, "stosb"}, {0xAB, "stosd"},
            {0xAC, "lodsb"}, {0xAD, "lodsd"}, {0xAE, "scasb"}, {0xAF, "scasd"},
        };
        const char* name = nullptr;
        for (const Simple& s : simple) if (s.op == op) name = s.name;
        if (name && o16 && op == 0xEF) name = "out dx, ax";
        if (name && o16 && op == 0xED) name = "in ax, dx";
        if (name && o16 && (op == 0xA5 || op == 0xAB || op == 0xAD || op == 0xAF)) {
            static const char* const w[4] = {"movsw", "stosw", "lodsw", "scasw"};
            name = w[op == 0xA5 ? 0 : op == 0xAB ? 1 : op == 0xAD ? 2 : 3];
        }
        if (name) o.put(name);
        else { o.put("db "); o.hex(op); }
    }
    return static_cast<int>(p - code);
}
