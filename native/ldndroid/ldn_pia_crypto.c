#include "ldn_pia_crypto.h"

#include <stdio.h>
#include <string.h>

#include "ldn_crypto.h"

/* Vendored zstd decoder (BSD-3, see third_party/zstd): the console compresses almost every
 * datagram, so reading one requires real decompression, not just raw blocks. */
#define ZSTD_STATIC_LINKING_ONLY
#include "third_party/zstd/lib/zstd.h"

static const uint8_t kSessionKey[16] = {0x83, 0xca, 0x7f, 0xab, 0x73, 0x4c, 0x34, 0x63,
                                        0x3b, 0x10, 0x18, 0x35, 0x26, 0xc1, 0xe8, 0x5b};
static const uint8_t kMagic[4] = {0x32, 0xab, 0x98, 0x64};

uint32_t ldn_pia_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)(0u - (crc & 1u)));
    }
    return ~crc;
}

void ldn_pia_crypto_init(ldn_pia_crypto_t *crypto, const uint8_t ssid[16])
{
    ldn_aes128_ecb(ssid, kSessionKey, crypto->key, 0); /* AES-ECB encrypt of the SSID */
    crypto->netId = ldn_pia_crc32(ssid + 1, 15);
}

static void wb16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void wb64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (56 - 8 * i));
}

static uint32_t bb32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int parse_ip(const char *text, uint8_t out[4])
{
    unsigned a, b, c, d;
    if (!text || sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    if (a > 255 || b > 255 || c > 255 || d > 255) return 0;
    out[0] = (uint8_t)a;
    out[1] = (uint8_t)b;
    out[2] = (uint8_t)c;
    out[3] = (uint8_t)d;
    return 1;
}

/* nonce = network id XOR sender address, then the 8-byte seed from the header */
static int build_nonce(const ldn_pia_crypto_t *crypto, const char *ip, const uint8_t seed[8],
                       uint8_t out[12])
{
    uint8_t address[4];
    if (!parse_ip(ip, address)) return 0;
    wb16(out, (uint16_t)((crypto->netId ^ bb32(address)) >> 16));
    wb16(out + 2, (uint16_t)(crypto->netId ^ bb32(address)));
    memcpy(out + 4, seed, 8);
    return 1;
}

int ldn_pia_encrypt(const ldn_pia_crypto_t *crypto, const uint8_t *body, size_t bodyLen,
                   const char *sourceIp, uint16_t destination, uint16_t source, uint16_t packet,
                   uint64_t nonce, uint8_t flags, uint8_t footer, uint8_t *out, size_t outCap)
{
    if (!crypto || !out || !body) return -1;
    if (bodyLen + LDN_PIA_HEADER > outCap) return -1;
    uint8_t *header = out;
    memcpy(header, kMagic, 4);
    header[4] = 0x90;
    header[5] = flags;
    wb16(header + 6, destination);
    wb16(header + 8, source);
    wb16(header + 10, packet);
    header[12] = footer;
    wb64(header + 13, nonce);
    uint8_t iv[12];
    if (!build_nonce(crypto, sourceIp, header + 13, iv)) return -1;
    if (ldn_aes128_gcm(crypto->key, 16, iv, 12, NULL, 0, body, bodyLen, out + LDN_PIA_HEADER,
                       out + 21, LDN_PIA_TAG_LEN, 1) != 1)
        return -1;
    return (int)(LDN_PIA_HEADER + bodyLen);
}

int ldn_pia_decrypt(const ldn_pia_crypto_t *crypto, const uint8_t *datagram, size_t length,
                   const char *sourceIp, uint8_t *out, size_t outCap)
{
    if (!crypto || !datagram || !out) return -1;
    if (length < LDN_PIA_HEADER || memcmp(datagram, kMagic, 4) != 0) return -1;
    size_t body = length - LDN_PIA_HEADER;
    if (body > outCap) return -1;
    uint8_t iv[12];
    if (!build_nonce(crypto, sourceIp, datagram + 13, iv)) return -1;
    /* wire order: header, tag, ciphertext */
    if (ldn_aes128_gcm(crypto->key, 16, iv, 12, NULL, 0, datagram + LDN_PIA_HEADER, body, out,
                       (uint8_t *)(datagram + 21), LDN_PIA_TAG_LEN, 0) != 1)
        return -1;
    return (int)body;
}

/* ---- zstd ---------------------------------------------------------------------------- */

/* Sending never needs a compressor: a raw block is valid zstd, and that is what Pia's own
 * host sends for small bodies. Frame header 0x00 (no dictionary, no content size, no
 * checksum), window descriptor 0x18 (the canonical form the console's host uses), then one
 * raw block marked last. Verified against an independent zstd decoder. */
int ldn_pia_compress_raw(const uint8_t *in, size_t len, uint8_t *out, size_t outCap)
{
    if (!in || !out) return -1;
    if (len > 0x1ffff) return -1;                     /* reference limit (131071 bytes) */
    if (len + 9 > outCap) return -1;
    out[0] = 0x28;                                    /* magic 0xFD2FB528, little-endian */
    out[1] = 0xb5;
    out[2] = 0x2f;
    out[3] = 0xfd;
    out[4] = 0x00;                                    /* frame header descriptor */
    out[5] = 0x18;                                    /* window descriptor */
    uint32_t blockHeader = (uint32_t)((uint32_t)len << 3 | 0u << 1 | 1u);
    out[6] = (uint8_t)blockHeader;
    out[7] = (uint8_t)(blockHeader >> 8);
    out[8] = (uint8_t)(blockHeader >> 16);
    memcpy(out + 9, in, len);
    return (int)(9 + len);
}

/* Raw/RLE block decoder. Used when the zstd context cannot be allocated (a phone with a
 * very fragmented heap), so the daemon can still read uncompressed datagrams. */
static int decompress_blocks(const uint8_t *in, size_t len, uint8_t *out, size_t outCap)
{
    if (len < 5 || in[0] != 0x28 || in[1] != 0xb5 || in[2] != 0x2f || in[3] != 0xfd) return -1;
    uint8_t descriptor = in[4];
    size_t read = 5;
    int singleSegment = (descriptor >> 5) & 1;
    int contentSizeFlag = descriptor >> 6;
    int checksum = (descriptor >> 2) & 1;
    int dictFlag = descriptor & 3;
    size_t skip = 0;
    if (!singleSegment) skip += 1;                    /* window descriptor */
    skip += dictFlag == 1 ? 1 : dictFlag == 2 ? 2 : dictFlag == 3 ? 4 : 0;
    if (contentSizeFlag == 0) skip += singleSegment ? 1 : 0;
    else skip += (size_t)1 << contentSizeFlag;        /* 1->2, 2->4, 3->8 bytes */
    if (read + skip > len) return -1;
    read += skip;
    size_t written = 0;
    for (;;) {
        if (len - read < 3) return -1;
        uint32_t header = (uint32_t)in[read] | (uint32_t)in[read + 1] << 8 |
                          (uint32_t)in[read + 2] << 16;
        read += 3;
        int last = (int)(header & 1);
        int type = (int)((header >> 1) & 3);
        size_t size = header >> 3;
        if (type == 0) {
            if (read + size > len || written + size > outCap) return -1;
            memcpy(out + written, in + read, size);
            read += size;
            written += size;
        } else if (type == 1) {
            if (read + 1 > len || written + size > outCap) return -1;
            memset(out + written, in[read], size);
            read += 1;
            written += size;
        } else if (type == 3) {
            return -1;
        } else {
            return -2;                                /* compressed: needs the real decoder */
        }
        if (last) break;
    }
    if (checksum) {
        if (len - read < 4) return -1;
        uint32_t expected = (uint32_t)in[read] | (uint32_t)in[read + 1] << 8 |
                            (uint32_t)in[read + 2] << 16 | (uint32_t)in[read + 3] << 24;
        if (ldn_pia_crc32(out, written) != expected) return -1;
        read += 4;
    }
    return (int)written;
}

static ZSTD_DCtx *sDecodeContext;
static int sDecodeContextFailed;

int ldn_pia_decompress(const uint8_t *in, size_t len, uint8_t *out, size_t outCap)
{
    if (!in || !out) return -1;
    if (len < 4 || in[0] != 0x28 || in[1] != 0xb5 || in[2] != 0x2f || in[3] != 0xfd) return -1;
    if (!sDecodeContext && !sDecodeContextFailed) {
        sDecodeContext = ZSTD_createDCtx();
        if (!sDecodeContext) sDecodeContextFailed = 1;
    }
    if (sDecodeContext) {
        size_t written = ZSTD_decompressDCtx(sDecodeContext, out, outCap, in, len);
        if (ZSTD_isError(written)) return -2;          /* not a frame we can read */
        ZSTD_DCtx_reset(sDecodeContext, ZSTD_reset_session_only);
        return (int)written;
    }
    return decompress_blocks(in, len, out, outCap);
}

int ldn_pia_decompress_available(void) { return !sDecodeContextFailed; }
