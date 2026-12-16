// Standard FIPS 180-4 SHA-256, HMAC-SHA256, and PBKDF2-HMAC-SHA256.
#pragma once
#include <stddef.h>
#include <stdint.h>

void sha256(const uint8_t* data, size_t len, uint8_t out[32]);
void hmac_sha256(const uint8_t* key, size_t key_len, const uint8_t* data, size_t data_len, uint8_t out[32]);
void pbkdf2_sha256(const uint8_t* password, size_t pass_len, const uint8_t* salt, size_t salt_len,
                   uint32_t iterations, uint8_t out[32]);
bool ct_equal(const uint8_t* a, const uint8_t* b, size_t len);
void csprng_seed(uint32_t entropy);
void csprng_bytes(uint8_t* out, size_t len);
