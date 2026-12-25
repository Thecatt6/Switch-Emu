/* Pia transport crypto and framing — the layer between the FRLG game session and the room's
 * UDP datagrams. Port of GB-Link's pia_crypto (AGPL-3.0), reimplemented on top of our own
 * ldn_crypto so the daemon keeps zero external dependencies.
 *
 * Wire datagram (big-endian):
 *   0x00  magic 32 ab 98 64
 *   0x04  0x90 | flags
 *   0x06  u16 destination id
 *   0x08  u16 source id
 *   0x0A  u16 packet counter
 *   0x0C  footer byte
 *   0x0D  u64 nonce
 *   0x15  AES-GCM tag (8 bytes)
 *   0x1D  ciphertext body
 * The GCM nonce is (network id XOR source IPv4, seed from the header), so a datagram only
 * authenticates against the address it claims to come from. */
#ifndef LDNDROID_LDN_PIA_CRYPTO_H
#define LDNDROID_LDN_PIA_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#define LDN_PIA_MAX_DATAGRAM 1472
#define LDN_PIA_MAX_INFLATE 12288
#define LDN_PIA_HEADER 29
#define LDN_PIA_TAG_LEN 8

typedef struct {
    uint8_t key[16];
    uint32_t netId;
} ldn_pia_crypto_t;

/* Session key from the room's SSID: AES-ECB(session key, SSID). */
void ldn_pia_crypto_init(ldn_pia_crypto_t *crypto, const uint8_t ssid[16]);

uint32_t ldn_pia_crc32(const uint8_t *data, size_t length);

/* Encrypts `body` into a complete datagram. Returns its length, or -1. */
int ldn_pia_encrypt(const ldn_pia_crypto_t *crypto, const uint8_t *body, size_t bodyLen,
                   const char *sourceIp, uint16_t destination, uint16_t source, uint16_t packet,
                   uint64_t nonce, uint8_t flags, uint8_t footer, uint8_t *out, size_t outCap);

/* Decrypts a datagram received from `sourceIp`. Returns the body length, or -1 (bad magic,
 * short frame, tag mismatch, or a source address that does not match the nonce). */
int ldn_pia_decrypt(const ldn_pia_crypto_t *crypto, const uint8_t *datagram, size_t length,
                   const char *sourceIp, uint8_t *out, size_t outCap);

/* zstd: the console compresses most datagrams, so decoding is required to read them.
 * Sending needs no compressor — a raw block is valid zstd and is what Pia accepts. */
int ldn_pia_compress_raw(const uint8_t *in, size_t len, uint8_t *out, size_t outCap);
/* Decompressed length; -1 for a frame that is not zstd at all, -2 when the frame cannot be
 * decoded (truncated/unsupported). Full zstd decoder vendored in third_party/zstd. */
int ldn_pia_decompress(const uint8_t *in, size_t len, uint8_t *out, size_t outCap);
/* 0 when the zstd context could not be allocated (only raw/RLE frames decode then). */
int ldn_pia_decompress_available(void);

#endif
