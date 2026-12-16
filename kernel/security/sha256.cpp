#include "sha256.h"
#include "asmlib.h"

namespace {
constexpr uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

struct ShaCtx {
    uint32_t state[8];
    uint8_t buf[64];
    uint32_t buf_len;
    uint64_t total_bits;
};

void compress(ShaCtx& ctx, const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
               (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx.state[0], b = ctx.state[1], c = ctx.state[2], d = ctx.state[3];
    uint32_t e = ctx.state[4], f = ctx.state[5], g = ctx.state[6], h = ctx.state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    ctx.state[0] += a; ctx.state[1] += b; ctx.state[2] += c; ctx.state[3] += d;
    ctx.state[4] += e; ctx.state[5] += f; ctx.state[6] += g; ctx.state[7] += h;
}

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
            compress(ctx, ctx.buf);
            ctx.buf_len = 0;
        }
    }
}

void finish_ctx(ShaCtx& ctx, uint8_t out[32]) {
    ctx.buf[ctx.buf_len++] = 0x80;
    if (ctx.buf_len > 56) {
        while (ctx.buf_len < 64) ctx.buf[ctx.buf_len++] = 0;
        compress(ctx, ctx.buf);
        ctx.buf_len = 0;
    }
    while (ctx.buf_len < 56) ctx.buf[ctx.buf_len++] = 0;
    for (int i = 0; i < 8; i++) {
        ctx.buf[56 + i] = static_cast<uint8_t>((ctx.total_bits >> ((7 - i) * 8)) & 0xFF);
    }
    compress(ctx, ctx.buf);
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
