#include "sha256.h"
#include "asmlib.h"

namespace {
struct ShaCtx {
    uint32_t state[8];
    uint8_t buf[64];
    uint32_t buf_len;
    uint64_t total_bits;
};

void init_ctx(ShaCtx& ctx) {
    ctx.state[0] = 0x6a09e667; ctx.state[1] = 0xbb67ae85;
    ctx.state[2] = 0x3c6ef372; ctx.state[3] = 0xa54ff53a;
    ctx.state[4] = 0x510e527f; ctx.state[5] = 0x9b05688c;
    ctx.state[6] = 0x1f83d9ab; ctx.state[7] = 0x5be0cd19;
    ctx.buf_len = 0;
    ctx.total_bits = 0;
}

void update_ctx(ShaCtx& ctx, const uint8_t* data, size_t len) {
    ctx.total_bits += static_cast<uint64_t>(len) * 8u;
    for (size_t i = 0; i < len; i++) {
        ctx.buf[ctx.buf_len++] = data[i];
        if (ctx.buf_len == 64) {
            asm_sha256_compress(ctx.state, ctx.buf);
            ctx.buf_len = 0;
        }
    }
}

void finish_ctx(ShaCtx& ctx, uint8_t out[32]) {
    ctx.buf[ctx.buf_len++] = 0x80;
    if (ctx.buf_len > 56) {
        while (ctx.buf_len < 64) ctx.buf[ctx.buf_len++] = 0;
        asm_sha256_compress(ctx.state, ctx.buf);
        ctx.buf_len = 0;
    }
    while (ctx.buf_len < 56) ctx.buf[ctx.buf_len++] = 0;
    for (int i = 0; i < 8; i++) {
        ctx.buf[56 + i] = static_cast<uint8_t>((ctx.total_bits >> ((7 - i) * 8)) & 0xFF);
    }
    asm_sha256_compress(ctx.state, ctx.buf);
    for (int i = 0; i < 8; i++) {
        out[i * 4 + 0] = static_cast<uint8_t>(ctx.state[i] >> 24);
        out[i * 4 + 1] = static_cast<uint8_t>(ctx.state[i] >> 16);
        out[i * 4 + 2] = static_cast<uint8_t>(ctx.state[i] >> 8);
        out[i * 4 + 3] = static_cast<uint8_t>(ctx.state[i]);
    }
}
}  // namespace

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
    ShaCtx ctx;
    init_ctx(ctx);
    if (len > 0) update_ctx(ctx, data, len);
    finish_ctx(ctx, out);
}

void hmac_sha256(const uint8_t* key, size_t key_len, const uint8_t* data, size_t data_len, uint8_t out[32]) {
    uint8_t k0[64];
    memset(k0, 0, sizeof(k0));
    if (key_len > 64) {
        sha256(key, key_len, k0);
    } else if (key_len > 0) {
        memcpy(k0, key, key_len);
    }

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) {
        ipad[i] = k0[i] ^ 0x36;
        opad[i] = k0[i] ^ 0x5C;
    }

    ShaCtx inner;
    init_ctx(inner);
    update_ctx(inner, ipad, 64);
    if (data_len > 0) update_ctx(inner, data, data_len);
    uint8_t inner_hash[32];
    finish_ctx(inner, inner_hash);

    ShaCtx outer;
    init_ctx(outer);
    update_ctx(outer, opad, 64);
    update_ctx(outer, inner_hash, 32);
    finish_ctx(outer, out);
}

void pbkdf2_sha256(const uint8_t* password, size_t pass_len, const uint8_t* salt, size_t salt_len,
                   uint32_t iterations, uint8_t out[32]) {
    uint8_t salt_block[68];
    size_t slen = salt_len > 64 ? 64 : salt_len;
    if (slen > 0) memcpy(salt_block, salt, slen);
    salt_block[slen + 0] = 0;
    salt_block[slen + 1] = 0;
    salt_block[slen + 2] = 0;
    salt_block[slen + 3] = 1;

    uint8_t u[32], acc[32];
    hmac_sha256(password, pass_len, salt_block, slen + 4, u);
    memcpy(acc, u, 32);
    for (uint32_t i = 1; i < iterations; i++) {
        hmac_sha256(password, pass_len, u, 32, u);
        for (int b = 0; b < 32; b++) acc[b] ^= u[b];
    }
    memcpy(out, acc, 32);
}

bool ct_equal(const uint8_t* a, const uint8_t* b, size_t len) {
    uint8_t diff = 0;
    for (size_t i = 0; i < len; i++) diff |= a[i] ^ b[i];
    return diff == 0;
}

namespace {
uint8_t rng_pool[32] = {
    0x54, 0x72, 0x69, 0x4F, 0x53, 0x2D, 0x45, 0x6E,
    0x74, 0x72, 0x6F, 0x70, 0x79, 0x2D, 0x50, 0x30,
};
uint32_t rng_counter = 1;

uint32_t read_tsc_low() {
    uint64_t t = asm_rdtsc();
    return static_cast<uint32_t>(t) ^ static_cast<uint32_t>(t >> 32);
}
}  // namespace

void csprng_seed(uint32_t entropy) {
    uint8_t msg[44];
    memcpy(msg, rng_pool, 32);
    uint32_t t = read_tsc_low() ^ entropy;
    uint32_t c = rng_counter++;
    memcpy(msg + 32, &t, 4);
    memcpy(msg + 36, &entropy, 4);
    memcpy(msg + 40, &c, 4);
    sha256(msg, sizeof(msg), rng_pool);
}

void csprng_bytes(uint8_t* out, size_t len) {
    if (!out || len == 0) return;
    size_t pos = 0;
    while (pos < len) {
        csprng_seed(read_tsc_low());
        uint8_t blk[32];
        uint32_t c = rng_counter++;
        uint8_t msg[36];
        memcpy(msg, rng_pool, 32);
        memcpy(msg + 32, &c, 4);
        sha256(msg, sizeof(msg), blk);
        size_t chunk = len - pos;
        if (chunk > 32) chunk = 32;
        memcpy(out + pos, blk, chunk);
        pos += chunk;
    }
}
