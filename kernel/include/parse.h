// Text to number conversion. Accepts decimal and 0x hexadecimal. Returns false
// for empty text, stray characters and values that do not fit.
#pragma once
#include <stdint.h>

bool parse_u32(const char* text, uint32_t& value);
bool parse_i32(const char* text, int& value);  // also accepts a leading '-'
