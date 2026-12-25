#include "ldn_crypto.h"

#include <string.h>

/* ---------------- SHA-256 ---------------- */

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(const uint8_t *p, uint32_t *h)
{
    uint32_t w[64], a, b, c, d, e, f, g, hh, t1, t2;
    for (int i = 0; i < 16; ++i)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
               ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        t1 = hh + S1 + ch + K256[i] + w[i];
        uint32_t S0 = ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22);
        uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        t2 = S0 + mj;
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void ldn_sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t block[64];
    size_t full = len & ~(size_t)63;
    for (size_t i = 0; i < full; i += 64) sha256_block(data + i, h);
    size_t rest = len - full;
    memcpy(block, data + full, rest);
    block[rest++] = 0x80;
    if (rest > 56) {
        memset(block + rest, 0, 64 - rest);
        sha256_block(block, h);
        rest = 0;
    }
    memset(block + rest, 0, 56 - rest);
    uint64_t bits = (uint64_t)len * 8;
    for (int i = 0; i < 8; ++i) block[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_block(block, h);
    for (int i = 0; i < 8; ++i) {
        out[4 * i] = (uint8_t)(h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(h[i] >> 8);
        out[4 * i + 3] = (uint8_t)h[i];
    }
}

void ldn_hmac_sha256(const uint8_t *key, size_t key_len, const uint8_t *data, size_t len,
                     uint8_t out[32])
{
    uint8_t k[64], pad[64], inner[32];
    memset(k, 0, sizeof(k));
    if (key_len > 64) { ldn_sha256(key, key_len, k); } else { memcpy(k, key, key_len); }
    for (int i = 0; i < 64; ++i) pad[i] = k[i] ^ 0x36;
    uint8_t buf[64];
    /* sha256(pad || data): two-pass with a running state would be cleaner but the
     * payloads here are small enough to do pad-only hashing + data in one call. */
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    sha256_block(pad, h);
    size_t full = len & ~(size_t)63;
    for (size_t i = 0; i < full; i += 64) sha256_block(data + i, h);
    size_t rest = len - full;
    memcpy(buf, data + full, rest);
    buf[rest++] = 0x80;
    if (rest > 56) {
        memset(buf + rest, 0, 64 - rest);
        sha256_block(buf, h);
        rest = 0;
    }
    memset(buf + rest, 0, 56 - rest);
    uint64_t bits = (uint64_t)(64 + len) * 8;
    for (int i = 0; i < 8; ++i) buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_block(buf, h);
    for (int i = 0; i < 8; ++i) {
        inner[4 * i] = (uint8_t)(h[i] >> 24);
        inner[4 * i + 1] = (uint8_t)(h[i] >> 16);
        inner[4 * i + 2] = (uint8_t)(h[i] >> 8);
        inner[4 * i + 3] = (uint8_t)h[i];
    }
    for (int i = 0; i < 64; ++i) pad[i] = k[i] ^ 0x5c;
    uint8_t both[96];
    memcpy(both, pad, 64);
    memcpy(both + 64, inner, 32);
    ldn_sha256(both, 96, out);
    memset(k, 0, sizeof(k));
}

/* ---------------- AES-128 ---------------- */

static const uint8_t SBOX[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16};

static const uint8_t RSBOX[256] = {
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d};

#define GF8(a, b) ((b) & 1 ? (a) : 0) ^ \
                  ((b) & 2 ? (((a) << 1) ^ (((a) & 0x80) ? 0x1b : 0)) : 0) ^ \
                  ((b) & 4 ? (((a) << 2) ^ ((((a) & 0x40) ? 0x1b : 0) ^ (((a) & 0x80) ? 0x36 : 0))) : 0) ^ \
                  ((b) & 8 ? (((a) << 3) ^ ((((a) & 0x20) ? 0x1b : 0) ^ (((a) & 0x40) ? 0x36 : 0) ^ (((a) & 0x80) ? 0x6c : 0))) : 0)
#define XTIME(a) ((uint8_t)(((a) << 1) ^ (((a) & 0x80) ? 0x1b : 0)))
#define MUL2(a) XTIME(a)
#define MUL3(a) ((uint8_t)(XTIME(a) ^ (a)))

static uint8_t mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = XTIME(a);
        b >>= 1;
    }
    return r;
}

void ldn_aes128_expand(const uint8_t key[16], uint8_t rk[176])
{
    static const uint8_t rcon[10] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36};
    memcpy(rk, key, 16);
    for (int i = 4; i < 44; ++i) {
        uint8_t t[4];
        memcpy(t, rk + (i - 1) * 4, 4);
        if (i % 4 == 0) {
            uint8_t tmp = t[0];
            t[0] = SBOX[t[1]] ^ rcon[i / 4 - 1];
            t[1] = SBOX[t[2]];
            t[2] = SBOX[t[3]];
            t[3] = SBOX[tmp];
        }
        for (int j = 0; j < 4; ++j) rk[i * 4 + j] = rk[(i - 4) * 4 + j] ^ t[j];
    }
}

static void add_round_key(uint8_t s[16], const uint8_t *rk)
{
    for (int i = 0; i < 16; ++i) s[i] ^= rk[i];
}

static void encrypt_block(const uint8_t rk[176], const uint8_t in[16], uint8_t out[16])
{
    uint8_t s[16];
    memcpy(s, in, 16);
    add_round_key(s, rk);
    for (int round = 1; round < 10; ++round) {
        for (int i = 0; i < 16; ++i) s[i] = SBOX[s[i]];
        uint8_t t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
        t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[3]; s[3] = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = t;
        for (int c = 0; c < 4; ++c) {
            uint8_t a0 = s[4 * c], a1 = s[4 * c + 1], a2 = s[4 * c + 2], a3 = s[4 * c + 3];
            s[4 * c] = MUL2(a0) ^ MUL3(a1) ^ a2 ^ a3;
            s[4 * c + 1] = a0 ^ MUL2(a1) ^ MUL3(a2) ^ a3;
            s[4 * c + 2] = a0 ^ a1 ^ MUL2(a2) ^ MUL3(a3);
            s[4 * c + 3] = MUL3(a0) ^ a1 ^ a2 ^ MUL2(a3);
        }
        add_round_key(s, rk + 16 * round);
    }
    for (int i = 0; i < 16; ++i) s[i] = SBOX[s[i]];
    uint8_t t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
    t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
    t = s[3]; s[3] = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = t;
    add_round_key(s, rk + 160);
    memcpy(out, s, 16);
}

static void decrypt_block(const uint8_t rk[176], const uint8_t in[16], uint8_t out[16])
{
    uint8_t s[16];
    memcpy(s, in, 16);
    add_round_key(s, rk + 160);
    for (int round = 9; round > 0; --round) {
        for (int i = 0; i < 16; ++i) s[i] = RSBOX[s[i]];
        uint8_t t = s[1]; s[1] = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = t;
        t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
        add_round_key(s, rk + 16 * round);
        for (int c = 0; c < 4; ++c) {
            uint8_t a0 = s[4 * c], a1 = s[4 * c + 1], a2 = s[4 * c + 2], a3 = s[4 * c + 3];
            s[4 * c] = mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9);
            s[4 * c + 1] = mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13);
            s[4 * c + 2] = mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11);
            s[4 * c + 3] = mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14);
        }
    }
    for (int i = 0; i < 16; ++i) s[i] = RSBOX[s[i]];
    uint8_t t = s[1]; s[1] = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = t;
    t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
    t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
    add_round_key(s, rk);
    memcpy(out, s, 16);
}

void ldn_aes128_ecb(const uint8_t in[16], const uint8_t key[16], uint8_t out[16], int dec)
{
    uint8_t rk[176];
    ldn_aes128_expand(key, rk);
    if (dec) decrypt_block(rk, in, out);
    else encrypt_block(rk, in, out);
    memset(rk, 0, sizeof(rk));
}

void ldn_aes128_ctr(const uint8_t *key, const uint8_t counter[16], const uint8_t *in, size_t len,
                    uint8_t *out)
{
    uint8_t rk[176], ctr[16], ks[16];
    ldn_aes128_expand(key, rk);
    memcpy(ctr, counter, 16);
    for (size_t off = 0; off < len; off += 16) {
        encrypt_block(rk, ctr, ks);
        size_t n = len - off < 16 ? len - off : 16;
        for (size_t i = 0; i < n; ++i) out[off + i] = in[off + i] ^ ks[i];
        for (int i = 15; i >= 0; --i) if (++ctr[i]) break;
    }
    memset(rk, 0, sizeof(rk));
}

/* ---------------- AES-128-GCM ---------------- */

static void gcm_gf_mult(const uint8_t x[16], const uint8_t y[16], uint8_t out[16])
{
    uint8_t z[16] = {0}, v[16];
    memcpy(v, x, 16);
    for (int i = 0; i < 128; ++i) {
        if (y[i / 8] & (0x80 >> (i % 8))) for (int j = 0; j < 16; ++j) z[j] ^= v[j];
        int carry = v[15] & 1;
        for (int j = 15; j > 0; --j) v[j] = (uint8_t)((v[j] >> 1) | (v[j - 1] << 7));
        v[0] >>= 1;
        if (carry) v[0] ^= 0xe1;
    }
    memcpy(out, z, 16);
}

static void gcm_ghash(const uint8_t h[16], const uint8_t *aad, size_t aad_len, const uint8_t *ct,
                      size_t ct_len, uint8_t y[16])
{
    uint8_t block[16], tmp[16];
    memset(y, 0, 16);
    size_t full = aad_len & ~(size_t)15;
    for (size_t i = 0; i < full; i += 16) {
        for (int j = 0; j < 16; ++j) block[j] = y[j] ^ aad[i + j];
        gcm_gf_mult(block, h, y);
    }
    if (aad_len % 16) {
        memset(block, 0, 16);
        memcpy(block, aad + full, aad_len % 16);
        for (int j = 0; j < 16; ++j) block[j] ^= y[j];
        gcm_gf_mult(block, h, y);
    }
    full = ct_len & ~(size_t)15;
    for (size_t i = 0; i < full; i += 16) {
        for (int j = 0; j < 16; ++j) block[j] = y[j] ^ ct[i + j];
        gcm_gf_mult(block, h, y);
    }
    if (ct_len % 16) {
        memset(block, 0, 16);
        memcpy(block, ct + full, ct_len % 16);
        for (int j = 0; j < 16; ++j) block[j] ^= y[j];
        gcm_gf_mult(block, h, y);
    }
    uint64_t a = (uint64_t)aad_len * 8, c = (uint64_t)ct_len * 8;
    memset(block, 0, 16);
    for (int i = 0; i < 8; ++i) block[i] = (uint8_t)(a >> (56 - 8 * i));
    for (int i = 0; i < 8; ++i) block[8 + i] = (uint8_t)(c >> (56 - 8 * i));
    for (int j = 0; j < 16; ++j) block[j] ^= y[j];
    gcm_gf_mult(block, h, tmp);
    memcpy(y, tmp, 16);
}

int ldn_aes128_gcm(const uint8_t *key, size_t key_len, const uint8_t *nonce, size_t nonce_len,
                   const uint8_t *aad, size_t aad_len, const uint8_t *in, size_t in_len,
                   uint8_t *out, uint8_t *tag, size_t tag_len, int enc)
{
    /* shortened tags (Pia uses 8 bytes, GCM spec allows 4..16) */
    if (key_len != 16 || tag_len < 4 || tag_len > 16) return -1;
    uint8_t rk[176], h[16], j0[16], eky0[16], s[16];
    ldn_aes128_expand(key, rk);
    memset(h, 0, 16);
    encrypt_block(rk, h, h);
    memset(j0, 0, 16);
    if (nonce_len == 12) {
        memcpy(j0, nonce, 12);
        j0[15] = 1;
    } else {
        /* len(nonce) || 0x80^pad || 64-bit len  — 32-bit GHASH via gcm_ghash with ct=0 */
        uint8_t nb[16];
        size_t full = nonce_len & ~(size_t)15;
        memset(s, 0, 16);
        for (size_t i = 0; i < full; i += 16) {
            for (int j = 0; j < 16; ++j) nb[j] = s[j] ^ nonce[i + j];
            gcm_gf_mult(nb, h, s);
        }
        if (nonce_len % 16) {
            memset(nb, 0, 16);
            memcpy(nb, nonce + full, nonce_len % 16);
            for (int j = 0; j < 16; ++j) nb[j] ^= s[j];
            gcm_gf_mult(nb, h, s);
        }
        uint64_t bits = (uint64_t)nonce_len * 8;
        memset(nb, 0, 16);
        for (int i = 0; i < 8; ++i) nb[8 + i] = (uint8_t)(bits >> (56 - 8 * i));
        for (int j = 0; j < 16; ++j) nb[j] ^= s[j];
        gcm_gf_mult(nb, h, j0);
    }
    uint8_t y0[16];
    memcpy(y0, j0, 16);
    encrypt_block(rk, y0, eky0);
    /* encryption/decryption uses counter starting at inc32(J0) */
    uint8_t ctr[16];
    memcpy(ctr, j0, 16);
    if (++ctr[15] == 0) ++ctr[14];
    uint8_t tmp_tag[16];
    if (enc) {
        ldn_aes128_ctr(key, ctr, in, in_len, out);
        gcm_ghash(h, aad, aad_len, out, in_len, tmp_tag);
    } else {
        gcm_ghash(h, aad, aad_len, in, in_len, tmp_tag);
        ldn_aes128_ctr(key, ctr, in, in_len, out);
    }
    for (int i = 0; i < 16; ++i) tmp_tag[i] ^= eky0[i];
    int ok = 0;
    for (size_t i = 0; i < tag_len; ++i) ok |= tmp_tag[i] ^ tag[i];
    memset(rk, 0, sizeof(rk));
    if (!enc && ok) return 0;   /* tag mismatch on decrypt */
    memcpy(tag, tmp_tag, tag_len);
    return 1;
}
