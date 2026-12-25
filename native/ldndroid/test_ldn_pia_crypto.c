/* Self-test of the Pia transport layer: datagram envelope, source-address binding, CRC32,
 * and the zstd raw-block encoder. Run by scripts/build-ldndroid.sh --host. */
#include <stdio.h>
#include <string.h>

#include "ldn_crypto.h"
#include "ldn_pia_crypto.h"

static int failures;

static void check(int condition, const char *what)
{
    if (!condition) {
        printf("FAIL %s\n", what);
        ++failures;
    } else {
        printf("ok %s\n", what);
    }
}

int main(void)
{
    /* CRC32 of "123456789" is 0xCBF43926 (standard check value) */
    check(ldn_pia_crc32((const uint8_t *)"123456789", 9) == 0xcbf43926u, "crc32 check value");

    uint8_t ssid[16];
    for (int i = 0; i < 16; ++i) ssid[i] = (uint8_t)(0x10 + i * 7);
    ldn_pia_crypto_t crypto;
    ldn_pia_crypto_init(&crypto, ssid);
    check(crypto.netId == ldn_pia_crc32(ssid + 1, 15), "network id is crc32 of ssid[1..15]");

    const char body[] = "Pia body: trade offer, 6 bytes of nothing";
    size_t bodyLen = sizeof(body) - 1;
    uint8_t datagram[LDN_PIA_MAX_DATAGRAM];
    int n = ldn_pia_encrypt(&crypto, (const uint8_t *)body, bodyLen, "169.254.73.2", 1, 2, 7,
                            0x0123456789abcdefULL, 0x40, 0x00, datagram, sizeof(datagram));
    check(n == (int)(LDN_PIA_HEADER + bodyLen), "datagram length is header + body");
    check(datagram[0] == 0x32 && datagram[1] == 0xab && datagram[2] == 0x98 && datagram[3] == 0x64,
          "magic 32 ab 98 64");
    check(datagram[4] == 0x90, "header byte 4 is 0x90");
    check(datagram[5] == 0x40, "flags carried");
    check(datagram[6] == 0 && datagram[7] == 1, "destination big-endian");
    check(datagram[10] == 0 && datagram[11] == 7, "packet counter big-endian");
    check(!memcmp(datagram + 13, "\x01\x23\x45\x67\x89\xab\xcd\xef", 8), "nonce big-endian");
    check(memcmp(datagram + LDN_PIA_HEADER, body, bodyLen) != 0, "body is encrypted");

    uint8_t plain[LDN_PIA_MAX_INFLATE];
    int got = ldn_pia_decrypt(&crypto, datagram, (size_t)n, "169.254.73.2", plain, sizeof(plain));
    check(got == (int)bodyLen, "decrypts to the same length");
    check(got > 0 && !memcmp(plain, body, bodyLen), "decrypts to the same bytes");

    /* a datagram only authenticates against the address it claims */
    check(ldn_pia_decrypt(&crypto, datagram, (size_t)n, "169.254.73.3", plain, sizeof(plain)) == -1,
          "wrong source address rejected");

    /* tampering with the body or the tag must fail */
    uint8_t tampered[LDN_PIA_MAX_DATAGRAM];
    memcpy(tampered, datagram, (size_t)n);
    tampered[LDN_PIA_HEADER] ^= 1;
    check(ldn_pia_decrypt(&crypto, tampered, (size_t)n, "169.254.73.2", plain, sizeof(plain)) == -1,
          "modified body rejected");
    memcpy(tampered, datagram, (size_t)n);
    tampered[21] ^= 0x80;
    check(ldn_pia_decrypt(&crypto, tampered, (size_t)n, "169.254.73.2", plain, sizeof(plain)) == -1,
          "modified tag rejected");
    /* a different room key must not decrypt it */
    ldn_pia_crypto_t other;
    uint8_t otherSsid[16];
    memcpy(otherSsid, ssid, 16);
    otherSsid[5] ^= 0xff;
    ldn_pia_crypto_init(&other, otherSsid);
    check(ldn_pia_decrypt(&other, datagram, (size_t)n, "169.254.73.2", plain, sizeof(plain)) == -1,
          "wrong room key rejected");

    /* short / bad magic */
    check(ldn_pia_decrypt(&crypto, datagram, 10, "169.254.73.2", plain, sizeof(plain)) == -1,
          "short datagram rejected");
    memcpy(tampered, datagram, 4);
    tampered[0] = 0;
    check(ldn_pia_decrypt(&crypto, tampered, 40, "169.254.73.2", plain, sizeof(plain)) == -1,
          "bad magic rejected");

    /* zstd raw block: what we send, and what the console reads back */
    const char payload[] = "reliable frame contents";
    size_t payloadLen = sizeof(payload) - 1;
    uint8_t framed[256];
    int framedLen = ldn_pia_compress_raw((const uint8_t *)payload, payloadLen, framed,
                                        sizeof(framed));
    check(framedLen == (int)(9 + payloadLen), "raw block length");
    check(framed[0] == 0x28 && framed[1] == 0xb5 && framed[2] == 0x2f && framed[3] == 0xfd,
          "zstd magic");
    check(framed[5] == 0x18, "window descriptor 0x18 (canonical)");
    check(framed[6] == (uint8_t)(payloadLen << 3 | 1), "block header: raw, last, size");
    check(!memcmp(framed + 9, payload, payloadLen), "payload follows the header");
    uint8_t inflated[256];
    int inflatedLen = ldn_pia_decompress(framed, (size_t)framedLen, inflated, sizeof(inflated));
    check(inflatedLen == (int)payloadLen && !memcmp(inflated, payload, payloadLen),
          "raw block decodes");
    check(ldn_pia_compress_raw((const uint8_t *)payload, payloadLen, framed, 4) == -1,
          "tiny output buffer refused");

    /* RLE block: type 1, one byte repeated */
    uint8_t rle[16] = {0x28, 0xb5, 0x2f, 0xfd, 0x00, 0x00};
    uint32_t header = (uint32_t)(5u << 3 | 1u << 1 | 1u); /* size 5, type RLE, last */
    rle[6] = (uint8_t)header;
    rle[7] = (uint8_t)(header >> 8);
    rle[8] = (uint8_t)(header >> 16);
    rle[9] = 'z';
    int rleLen = ldn_pia_decompress(rle, 10, inflated, sizeof(inflated));
    check(rleLen == 5 && !memcmp(inflated, "zzzzz", 5), "RLE block decodes");

    /* a compressed block is refused with -2 rather than returning garbage */
    uint8_t compressed[16] = {0x28, 0xb5, 0x2f, 0xfd, 0x00, 0x00};
    uint32_t cheader = (uint32_t)(4u << 3 | 2u << 1 | 1u);
    compressed[6] = (uint8_t)cheader;
    compressed[7] = (uint8_t)(cheader >> 8);
    compressed[8] = (uint8_t)(cheader >> 16);
    check(ldn_pia_decompress(compressed, 13, inflated, sizeof(inflated)) == -2,
          "compressed block reports -2 (decoder pending)");

    printf(failures ? "== FAILURES: %d ==\n" : "== ALL OK ==\n", failures);
    return failures ? 1 : 0;
}
