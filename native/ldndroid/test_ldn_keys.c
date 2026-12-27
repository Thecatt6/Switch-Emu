/* Self-test: reference vectors (python cryptography) + round trips. */
#include "ldn_crypto.h"
#include "ldn_keys.h"

#include <stdio.h>
#include <string.h>

static int fails;

static void check(const char *what, const uint8_t *got, const uint8_t *want, size_t n)
{
    if (memcmp(got, want, n)) {
        ++fails;
        printf("FAIL %s\n", what);
    } else {
        printf("ok %s\n", what);
    }
}

static const char *hex = "0123456789abcdef";
static void unhex(const char *s, uint8_t *out, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        out[i] = (uint8_t)(((strchr(hex, s[2 * i]) - hex) << 4) |
                           (strchr(hex, s[2 * i + 1]) - hex));
}

static void wb64_be(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (56 - 8 * i));
}

int ldn_test_keys(void)
{
    uint8_t key[16], pt[28], iv[16], aad[64], nonce[12], got[64], want[64];
    for (int i = 0; i < 16; ++i) key[i] = (uint8_t)i;
    for (int i = 0; i < 28; ++i) pt[i] = (uint8_t)(32 + i);
    memset(iv, 0, 16);
    for (int i = 0; i < 64; ++i) aad[i] = (uint8_t)i;
    memset(nonce, 0, 12);
    nonce[11] = 1;

    unhex("5be87e2e5b447c944b21c9af7756c0d8", want, 16);
    uint8_t enc[16];
    ldn_aes128_ecb(pt, key, enc, 0);
    check("aes-ecb-enc", enc, want, 16);
    uint8_t dec[16];
    ldn_aes128_ecb(enc, key, dec, 1);
    check("aes-ecb-dec", dec, pt, 16);

    unhex("e6801914a3aa7da54766ab498de5f656437721a6a1f58229714287d8", want, 28);
    ldn_aes128_ctr(key, iv, pt, 28, got);
    check("aes-ctr", got, want, 28);

    unhex("9af48d40e9ccec09666d6ed70f88200bec865b08c36231e086e923f1", want, 28);
    unhex("ff46bd305ec5b538f8c7c7659487ad89", want + 28, 16);
    ldn_aes128_gcm(key, 16, nonce, 12, aad, 64, pt, 28, got, got + 28, 16, 1);
    check("gcm-enc+tag", got, want, 44);
    uint8_t back[28];
    uint8_t tag2[16];
    memcpy(tag2, got + 28, 16);
    int rc = ldn_aes128_gcm(key, 16, nonce, 12, aad, 64, got, 28, back, tag2, 16, 0);
    check("gcm-dec", back, pt, 28);
    if (rc != 1) { ++fails; printf("FAIL gcm-dec-tag\n"); } else printf("ok gcm-dec-tag\n");
    memcpy(tag2, got + 28, 16);
    tag2[3] ^= 1;
    uint8_t bad[28];
    if (ldn_aes128_gcm(key, 16, nonce, 12, aad, 64, got, 28, bad, tag2, 16, 0) != 0) {
        ++fails;
        printf("FAIL gcm-badtag-reject\n");
    } else {
        printf("ok gcm-badtag-reject\n");
    }

    uint8_t data[100];
    for (int i = 0; i < 100; ++i) data[i] = (uint8_t)i;
    unhex("bce0aff19cf5aa6a7469a30d61d04e4376e4bbf6381052ee9e7f33925c954d52", want, 32);
    uint8_t sh[32];
    ldn_sha256(data, 100, sh);
    check("sha256", sh, want, 32);
    uint8_t hkey[32];
    for (int i = 0; i < 32; ++i) hkey[i] = (uint8_t)(64 + i);
    unhex("666d4bfc5b69faf3cc42445d0d16086b594cf196695720f3555eb3fa6560e411", want, 32);
    ldn_hmac_sha256(hkey, 32, data, 100, sh);
    check("hmac-sha256", sh, want, 32);

    /* key ladder round trip: store keys, derive network key, encode an advertisement,
     * decode it back (our own decode path is the host parse; verify GCM authenticity). */
    uint8_t mk[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    ldn_keys_store("aes_kek_generation_source", mk);
    mk[0] = 0xAA;
    ldn_keys_store("aes_key_generation_source", mk);
    mk[0] = 0x55;
    ldn_keys_store("master_key_12", mk);
    int k0, k1, k2, k3;
    ldn_keys_status(&k0, &k1, &k2, &k3);
    if (!k0 || !k1 || !k3 || !ldn_keys_supports(3)) {
        ++fails;
        printf("FAIL keys-status\n");
    } else {
        printf("ok keys-status\n");
    }

    ldn_network_t net;
    memset(&net, 0, sizeof(net));
    net.protocol = 3;
    net.version = 4;
    net.channel = 6;
    net.security = 1;
    net.app_version = 1;
    net.maximum = 8;
    net.communication_id = 0x0123456789abcdefULL;
    for (int i = 0; i < 16; ++i) net.ssid[i] = (uint8_t)('A' + i);
    for (int i = 0; i < 16; ++i) net.random[i] = (uint8_t)(0x80 + i);
    wb64_be(net.id, net.communication_id);
    net.id[10] = 0x12;
    net.id[11] = 0x34;
    memcpy(net.id + 16, net.ssid, 16);
    memcpy(net.members[0].mac, (uint8_t[6]){0x9c, 0x2f, 0x9d, 0x8d, 0xaa, 0x77}, 6);
    strcpy(net.members[0].ip, "169.254.10.1");
    strcpy(net.members[0].name, "TestHost");
    net.members[0].index = 0;
    net.member_count = 1;
    net.app_data_len = 8;
    memcpy(net.app_data, "APPDATA!", 8);

    uint8_t work[1536], adv[1536];
    int len = ldn_advert_encode(&net, (uint8_t[4]){1, 2, 3, 4}, adv, sizeof(adv), work, sizeof(work));
    if (len < 0) {
        ++fails;
        printf("FAIL advert-encode\n");
    } else {
        printf("ok advert-encode (%d bytes)\n", len);
        if (adv[45] != 3 || memcmp(adv, "\x7f\x00\x22\xaa\x04\x00\x01\x01", 8)) {
            ++fails;
            printf("FAIL advert-header\n");
        } else {
            printf("ok advert-header\n");
        }
        uint8_t key2[16];
        if (!ldn_keys_derive(3, net.id, 32, 1, key2)) {
            ++fails;
            printf("FAIL derive-adv\n");
        } else {
            uint8_t plain[1536];
            uint8_t nonce12[12] = {1, 2, 3, 4}; /* nonce4 all'inizio, come sul filo */
            int rc2 = ldn_aes128_gcm(key2, 16, nonce12, 12, adv + 12, 40,
                                     adv + 68, (size_t)(len - 68), plain, adv + 52, 16, 0);
            if (rc2 != 1 || memcmp(plain, net.random, 16)) {
                ++fails;
                printf("FAIL advert-roundtrip\n");
            } else {
                printf("ok advert-roundtrip\n");
            }
        }
    }

    /* same room, advertisement declared plain: the layout moves (hash at 0x28, data at 0x48)
     * and the size grows by 16. Titles that never enabled AES-GCM only accept this one. */
    int plainLen = ldn_advert_encode_ex(&net, (uint8_t[4]){1, 2, 3, 4}, 1, adv, sizeof(adv), work,
                                        sizeof(work));
    if (plainLen != len + 16) {
        ++fails;
        printf("FAIL advert-plain-length (%d vs %d)\n", plainLen, len + 16);
    } else {
        printf("ok advert-plain-length (%d bytes)\n", plainLen);
    }
    if (adv[45] != 1 || memcmp(adv, "\x7f\x00\x22\xaa\x04\x00\x01\x01", 8)) {
        ++fails;
        printf("FAIL advert-plain-header\n");
    } else {
        printf("ok advert-plain-header (encryption type 1)\n");
    }
    /* the clear-text data starts right after the 32-byte hash */
    if (memcmp(adv + 84, net.random, 16) || memcmp(adv + 84, net.random, 8)) {
        ++fails;
        printf("FAIL advert-plain-data\n");
    } else {
        printf("ok advert-plain-data (server random in chiaro a 0x48)\n");
    }
    /* hash is the SHA-256 of the payload with the hash field zeroed */
    {
        uint8_t copy[1536];
        uint8_t digest[32];
        memcpy(copy, adv, (size_t) plainLen);
        memcpy(digest, adv + 52, 32);
        memset(copy + 52, 0, 32);
        uint8_t expected[32];
        ldn_sha256(copy, (size_t) plainLen, expected);
        if (memcmp(digest, expected, 32)) {
            ++fails;
            printf("FAIL advert-plain-hash\n");
        } else {
            printf("ok advert-plain-hash (SHA-256 sul payload con hash azzerato)\n");
        }
    }

    /* the decoder must read back what the encoder produced: that is what will be pointed at a
     * real console's advertisement */
    {
        /* adv currently holds the plain advertisement: decoding it exercises the hash path */
        static char report[4096];
        int plainOk = ldn_advert_decode_report(adv, (size_t) plainLen, report, sizeof(report));
        if (!plainOk || !strstr(report, "hash: valido")) {
            ++fails;
            printf("FAIL advert-decode-plain\n%s\n", report);
        } else {
            printf("ok advert-decode-plain (hash verificato, campi letti)\n");
        }
        uint8_t gcm[1536];
        int gcmLen = ldn_advert_encode(&net, (uint8_t[4]){1, 2, 3, 4}, gcm, sizeof(gcm), work,
                                       sizeof(work));
        int ok = gcmLen > 0 ? ldn_advert_decode_report(gcm, (size_t) gcmLen, report,
                                                       sizeof(report)) : 0;
        if (!ok) {
            ++fails;
            printf("FAIL advert-decode\n");
        } else {
            int good = strstr(report, "commid=0123456789abcdef") && strstr(report, "scene=4660") &&
                       strstr(report, "app data: 8 B") &&
                       strstr(report, "4150504441544121") /* APPDATA! */ &&
                       strstr(report, "gcm: decifrato") && strstr(report, "name=\"TestHost\"");
            if (!good) {
                ++fails;
                printf("FAIL advert-decode-fields\n%s\n", report);
            } else {
                printf("ok advert-decode (commid, scena, membro, app data, GCM)\n");
            }
        }
    }

    /* the placeholder keys above are ours, not the console's: leave the keyring as we found it,
     * so `selftest all` does not make the next module decrypt a real advert with them */
    ldn_keys_clear();
    return fails;
}

#ifdef LDN_TEST_STANDALONE /* built as its own binary by scripts/build-ldndroid.sh */
int main(void)
{
    int failed = ldn_test_keys();
    printf(failed ? "== FAILURES: %d ==\n" : "== ALL OK ==\n", failed);
    return failed ? 1 : 0;
}
#endif
