#include "parse.h"

bool parse_u32(const char* text, uint32_t& value) {
    uint32_t base = 10;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text += 2;
    }
    if (!*text) return false;

    uint32_t result = 0;
    for (; *text; text++) {
        char c = *text;
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<uint32_t>(c - 'A' + 10);
        else return false;
        if (digit >= base) return false;
        if (result > (0xFFFFFFFFu - digit) / base) return false;  // would overflow
        result = result * base + digit;
    }
    value = result;
    return true;
}

bool parse_i32(const char* text, int& value) {
    bool negative = *text == '-';
    uint32_t magnitude;
    if (!parse_u32(text + negative, magnitude)) return false;
    if (magnitude > (negative ? 0x80000000u : 0x7FFFFFFFu)) return false;
    value = static_cast<int>(negative ? 0u - magnitude : magnitude);
    return true;
}
