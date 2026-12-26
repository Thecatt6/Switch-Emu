#include "ldn_keys.h"
#include "ldn_crypto.h"

#include <stdio.h>
#include <string.h>

static const char *const kNames[] = {"aes_kek_generation_source", "aes_key_generation_source",
                                     "master_key_00", "master_key_12"};
static uint8_t s_keys[4][16];
static int s_have[4];

int ldn_keys_store(const char *name, const uint8_t value[16])
{
    for (int i = 0; i < 4; ++i)
        if (!strcmp(name, kNames[i])) {
            memcpy(s_keys[i], value, 16);
            s_have[i] = 1;
            return 0;
        }
    return -1;
}

/* Drops every stored key. The self-tests use it: a module that installs placeholder keys must
 * give the keyring back empty, otherwise the next module sees keys that are not the console's
 * and fails on a decryption that was never going to work. */
void ldn_keys_clear(void)
{
    memset(s_keys, 0, sizeof(s_keys));
    memset(s_have, 0, sizeof(s_have));
}

void ldn_keys_status(int *kek, int *gen, int *master00, int *master12)
{
    if (kek) *kek = s_have[0];
    if (gen) *gen = s_have[1];
    if (master00) *master00 = s_have[2];
    if (master12) *master12 = s_have[3];
}

int ldn_keys_supports(int protocol)
{
    return s_have[0] && s_have[1] && s_have[protocol == 1 ? 2 : 3];
}

static const uint8_t kAdvertiseSeed[16] = {0x19, 0x18, 0x84, 0x74, 0x3e, 0x24, 0xc7, 0x7d,
                                           0x87, 0xc6, 0x9e, 0x42, 0x07, 0xd0, 0xc4, 0x38};
static const uint8_t kSessionSeed[16] = {0xf1, 0xe7, 0x01, 0x84, 0x19, 0xa8, 0x4f, 0x71,
                                         0x1d, 0xa7, 0x14, 0xc2, 0xcf, 0x91, 0x9c, 0x9c};

/* Nintendo's key ladder: each step decrypts a *source* block WITH the running key, so the
 * running key is the AES key and the source is the data. The first version of this function had
 * the two swapped (and the last step encrypting instead of decrypting), which produced
 * advertisements no console could ever decrypt: measured against a real FRLG advertisement
 * captured from the air, see test_ldn_advert_real.c. */
int ldn_keys_derive(int protocol, const uint8_t *data, size_t len, int advertise, uint8_t out[16])
{
    int slot = protocol == 1 ? 2 : 3;
    if (!s_have[slot] || !s_have[0] || !s_have[1]) return 0;
    uint8_t key[16], stage[16];
    ldn_aes128_ecb(s_keys[0], s_keys[slot], key, 1);          /* AES(master).decrypt(kek source) */
    ldn_aes128_ecb(advertise ? kAdvertiseSeed : kSessionSeed, key, stage, 1);
    ldn_aes128_ecb(s_keys[1], stage, key, 1);                 /* AES(stage).decrypt(kg source) */
    uint8_t digest[32];
    ldn_sha256(data, len, digest);
    ldn_aes128_ecb(digest, key, out, 1);                      /* AES(key).decrypt(sha256[:16]) */
    memset(key, 0, sizeof(key));
    memset(stage, 0, sizeof(stage));
    return 1;
}

static const uint8_t kNetworkSeed[64] = {
    0xfc, 0xb6, 0xf6, 0xad, 0xb9, 0xdf, 0xea, 0x66, 0xac, 0xa9, 0xc3, 0x26, 0x14, 0x9d, 0x2b, 0x3b,
    0x08, 0xa7, 0x81, 0x89, 0x5c, 0xbf, 0x78, 0xf7, 0x20, 0xd7, 0x8b, 0x85, 0xa5, 0x75, 0x84, 0xa9,
    0x96, 0x65, 0xd2, 0x37, 0x79, 0x7b, 0x2a, 0x41, 0xdd, 0xef, 0x14, 0x06, 0x3e, 0xc2, 0x8d, 0x25,
    0x91, 0x43, 0xaf, 0x78, 0x32, 0xfb, 0x3c, 0xbc, 0xf2, 0x75, 0x9c, 0xbf, 0xbd, 0xc8, 0x1d, 0x8c};

/* The Wi-Fi link of an LDN room is protected with the *data* key of the session, derived from
 * the server random plus the room password (kinnay/LDN: derive_data_key). The access point's
 * SSID is the hex of the 16 network id bytes, and this key is what a client must present. */
int ldn_keys_data_key(const uint8_t serverRandom[16], const uint8_t *password, size_t passwordLen,
                      int protocol, uint8_t out[16])
{
    uint8_t material[16 + 128];
    if (!serverRandom || passwordLen > sizeof(material) - 16) return 0;
    memcpy(material, serverRandom, 16);
    if (passwordLen) memcpy(material + 16, password, passwordLen);
    return ldn_keys_derive(protocol, material, 16 + passwordLen, 0, out);
}

int ldn_keys_network(const ldn_network_t *net, uint8_t out[16])
{
    uint8_t material[16 + sizeof(kNetworkSeed)];
    memcpy(material, net->random, 16);
    memcpy(material + 16, kNetworkSeed, sizeof(kNetworkSeed));
    return ldn_keys_derive(net->protocol, material, sizeof(material), 0, out);
}

/* ---------------- bin helpers (big-endian unless noted) ---------------- */

static void wb16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wb64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (56 - 8 * i));
}
static uint64_t b64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}

static void little_id(const ldn_network_t *net, uint8_t out[32])
{
    memcpy(out, net->id, 32);
    wb64(out, net->communication_id); /* overwritten as little-endian below */
    for (int i = 0; i < 8; ++i) out[i] = (uint8_t)(net->communication_id >> (8 * i));
    uint16_t w = (uint16_t)((net->id[10] << 8) | net->id[11]);
    out[10] = (uint8_t)w;
    out[11] = (uint8_t)(w >> 8);
}

/* ---------------- advertisement (protocol 3) ---------------- */

static const uint8_t kAdvHeaderMagic[8] = {0x7f, 0x00, 0x22, 0xaa, 0x04, 0x00, 0x01, 0x01};

int ldn_advert_encode(const ldn_network_t *net, const uint8_t nonce4[4], uint8_t *out, size_t cap,
                      uint8_t *work, size_t work_cap)
{
    return ldn_advert_encode_ex(net, nonce4, 3, out, cap, work, work_cap);
}

/* `encType` 3 = AES-GCM (tag at 0x28, data at 0x38) as GB-Link sends it; 1 = plain (SHA-256 at
 * 0x28, data at 0x48), the layout a title that never enabled AES-GCM expects. The console is
 * told which one it is by the byte at 0x21 (payload-relative), so this is a switch, not a
 * guess we have to bake in. */
int ldn_advert_encode_ex(const ldn_network_t *net, const uint8_t nonce4[4], int encType,
                         uint8_t *out, size_t cap, uint8_t *work, size_t work_cap)
{
    if (net->protocol != 3) return -1;
    int count = net->member_count;
    if (count < 1 || count > LDN_MAX_MEMBERS) return -1;
    if (net->app_data_len < 0 || net->app_data_len > LDN_MAX_APP_DATA) return -1;

    int app_at = 40 + 48 * count;
    int length = app_at + 2 + net->app_data_len;
    int header = encType == 3 ? 68 : 84;          /* GCM: 16-byte tag; plain: 32-byte hash */
    if (encType != 3 && encType != 1) return -1;
    if ((size_t)length > work_cap || (size_t)(header + length) > cap) return -1;
    uint8_t *plain = work;
    memset(plain, 0, (size_t)length);
    memcpy(plain, net->random, 16);
    wb64(plain + 16, net->challenge);
    plain[24] = (uint8_t)net->security;
    plain[25] = (uint8_t)net->policy;
    wb16(plain + 26, (uint16_t)net->app_version);
    wb16(plain + 36, (uint16_t)(2 << 10 | net->channel)); /* band 2 = 2.4 GHz */
    plain[38] = (uint8_t)net->maximum;
    plain[39] = (uint8_t)count;
    for (int i = 0; i < count; ++i) {
        uint8_t *m = plain + 40 + 48 * i;
        unsigned a, b, c, d;
        if (sscanf(net->members[i].ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return -1;
        m[0] = (uint8_t)a; m[1] = (uint8_t)b; m[2] = (uint8_t)c; m[3] = (uint8_t)d;
        memcpy(m + 4, net->members[i].mac, 6);
        m[10] = net->members[i].index;
        m[11] = net->members[i].platform;
        memcpy(m + 12, net->members[i].name, strlen(net->members[i].name) < 32
                                                 ? strlen(net->members[i].name) : 32);
    }
    wb16(plain + app_at, (uint16_t)net->app_data_len);
    memcpy(plain + app_at + 2, net->app_data, (size_t)net->app_data_len);

    memcpy(out, kAdvHeaderMagic, 8);
    memset(out + 8, 0, 4);
    memcpy(out + 12, net->id, 32);
    out[44] = (uint8_t)net->version;
    out[45] = (uint8_t)encType;
    wb16(out + 46, (uint16_t)length);
    memcpy(out + 48, nonce4, 4);

    if (encType == 1) {
        /* plain: data in the clear at 0x48, SHA-256 of the whole payload (hash zeroed). */
        memcpy(out + 84, plain, (size_t)length);
        memset(out + 52, 0, 32);
        ldn_sha256(out, (size_t)(84 + length), out + 52);
        return 84 + length;
    }

    uint8_t key[16], nonce[12] = {0};
    if (!ldn_keys_derive(net->protocol, net->id, 32, 1, key)) return -1;
    memcpy(nonce, nonce4, 4);
    int ok = ldn_aes128_gcm(key, 16, nonce, 12, out + 12, 40, plain, (size_t)length, out + 68,
                            out + 52, 16, 1);
    memset(key, 0, sizeof(key));
    return ok == 1 ? 68 + length : -1;
}

/* ---------------- advertisement decoding (what a real console sends) ---------------- */

static const char kHexDigits[] = "0123456789abcdef";

static size_t append_hex(char *out, size_t cap, size_t used, const uint8_t *data, size_t length)
{
    for (size_t i = 0; i < length && used + 3 < cap; ++i) {
        out[used++] = kHexDigits[data[i] >> 4];
        out[used++] = kHexDigits[data[i] & 15];
    }
    out[used] = 0;
    return used;
}

/* Decrypts an advertisement and returns the plaintext payload (server random, security, ...).
 * Returns the payload length, or 0 when the frame cannot be read with these keys. */
size_t ldn_advert_plain(const uint8_t *body, size_t len, uint8_t *out, size_t cap)
{
    if (!body || !out || len < 68 || memcmp(body, kAdvHeaderMagic, 8)) return 0;
    unsigned enc = body[45];
    unsigned size = (unsigned) (body[46] << 8) | body[47];
    if (size > cap) return 0;
    if (enc == 1) {
        if (len < 84 + size) return 0;
        memcpy(out, body + 84, size);
        return size;
    }
    if (enc != 3) return 0;
    if (len < 68 + size) return 0;
    uint8_t key[16], nonce[12] = {0};
    if (!ldn_keys_derive(3, body + 12, 32, 1, key)) return 0;
    memcpy(nonce, body + 48, 4);
    int ok = ldn_aes128_gcm(key, 16, nonce, 12, body + 12, 40, body + 68, size, out,
                            (uint8_t *) body + 52, 16, 0);
    memset(key, 0, sizeof(key));
    return ok == 1 ? size : 0;
}

int ldn_advert_decode_report(const uint8_t *body, size_t len, char *out, size_t cap)
{
    if (!body || !out || len < 68 || memcmp(body, kAdvHeaderMagic, 8)) return 0;
    unsigned version = body[44], enc = body[45];
    unsigned size = (unsigned)(body[46] << 8) | body[47];
    unsigned long long commId = 0;
    for (int i = 0; i < 8; ++i) commId = (commId << 8) | body[12 + i];
    unsigned scene = (unsigned)(body[22] << 8) | body[23];
    size_t used = 0;
    used += (size_t) snprintf(out + used, cap - used,
                              "session: commid=%016llx scene=%u version=%u enc=%u size=%u\n",
                              commId, scene, version, enc, size);
    used = append_hex(out, cap, used, body + 28, 16);
    used += (size_t) snprintf(out + used, cap - used, "<- ssid (16 B)\n");

    const uint8_t *data = NULL;
    if (enc == 1) {
        if (len < 84 + size) return 0;
        uint8_t copy[2048], digest[32];
        if (len > sizeof(copy)) return 0;
        memcpy(copy, body, len);
        memcpy(digest, body + 52, 32);
        memset(copy + 52, 0, 32);
        uint8_t expected[32];
        ldn_sha256(copy, len, expected);
        used += (size_t) snprintf(out + used, cap - used, "hash: %s\n",
                                  memcmp(digest, expected, 32) ? "NON VALIDO" : "valido");
        data = body + 84;
    } else if (enc == 3) {
        if (len < 68 + size) return 0;
        uint8_t key[16], nonce[12] = {0};
        static uint8_t buffer[2048];
        if (size > sizeof(buffer) - 16) return 0;
        if (!ldn_keys_derive(3, body + 12, 32, 1, key)) return 0;
        memcpy(nonce, body + 48, 4);
        int ok = ldn_aes128_gcm(key, 16, nonce, 12, body + 12, 40, body + 68, size, buffer,
                                (uint8_t *) body + 52, 16, 0);
        memset(key, 0, sizeof(key));
        used += (size_t) snprintf(out + used, cap - used, "gcm: %s\n",
                                  ok == 1 ? "decifrato" : "tag non valido (chiavi sbagliate?)");
        if (ok != 1) return 1;
        data = buffer;
    } else {
        used += (size_t) snprintf(out + used, cap - used, "enc %u non gestito\n", enc);
        return 1;
    }

    if (size < 40) return 1;
    unsigned count = data[39];
    unsigned appVersion = (unsigned)(data[26] << 8) | data[27];
    unsigned channelWord = (unsigned)(data[36] << 8) | data[37];
    used += (size_t) snprintf(out + used, cap - used,
                              "room: security=%u policy=%u app_version=%u band=%u channel=%u "
                              "max=%u count=%u\n",
                              data[24], data[25], appVersion, channelWord >> 10,
                              channelWord & 0x3ff, data[38], count);
    for (unsigned i = 0; i < count && i < 8; ++i) {
        const uint8_t *m = data + 40 + 48 * i;
        char name[33];
        size_t n = 0;
        for (; n < 32 && m[12 + n]; ++n) name[n] = (char) m[12 + n];
        name[n] = 0;
        used += (size_t) snprintf(out + used, cap - used,
                                  "member %u: ip=%u.%u.%u.%u mac=%02x%02x%02x%02x%02x%02x "
                                  "index=%u platform=%u name=\"%s\"\n",
                                  i, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9],
                                  m[10], m[11], name);
    }
    unsigned appAt = 40 + 48 * count;
    if (appAt + 2 <= size) {
        unsigned appLength = (unsigned)(data[appAt] << 8) | data[appAt + 1];
        if (appAt + 2 + appLength <= size) {
            used += (size_t) snprintf(out + used, cap - used, "app data: %u B\n  ", appLength);
            used = append_hex(out, cap, used, data + appAt + 2, appLength);
            used += (size_t) snprintf(out + used, cap - used, "\n");
        } else {
            used += (size_t) snprintf(out + used, cap - used,
                                      "app data: %u B ma il payload ne ha %u\n", appLength,
                                      size - appAt - 2);
        }
    }
    return 1;
}

/* ---------------- host authentication ---------------- */

static const uint8_t kAuthMagic[6] = {0x00, 0x22, 0xaa, 0x01, 0x02, 0x00};
static const uint8_t kChallengeKey[32] = {
    0xf8, 0x4b, 0x48, 0x7f, 0xb3, 0x72, 0x51, 0xc2, 0x63, 0xbf, 0x11, 0x60, 0x90, 0x36, 0x58, 0x92,
    0x66, 0xaf, 0x70, 0xca, 0x79, 0xb4, 0x4c, 0x93, 0xc7, 0x37, 0x0c, 0x57, 0x69, 0xc0, 0xf6, 0x02};

int ldn_host_parse_request(const ldn_network_t *net, const uint8_t *frame, size_t len,
                           ldn_host_request_t *out, uint8_t *work, size_t work_cap)
{
    if (len < 78 || memcmp(frame, kAuthMagic, 6) != 0) return 0;
    const uint8_t *header = frame + 6;
    uint8_t expected[32];
    little_id(net, expected);
    if (header[0] != net->version || header[3] != 0 ||
        memcmp(header + 8, expected, 32) != 0 || memcmp(header + 40, net->random, 16) != 0)
        return 0;
    /* header[5] is "padding (always 0)" per switchbrew but 1 in GB-Link's protocol-3
     * frames: accept both, the GCM tag below is the real check. */
    int size = header[1] | (header[4] << 8);
    if (len < (size_t)(78 + size + (net->protocol == 3 ? 16 : 0))) return 0;
    if ((size_t)size > work_cap) return 0;
    uint8_t *payload = work;
    memcpy(out->joiner_random, header + 56, 16);
    if (net->protocol == 3) {
        uint8_t key[16];
        if (!ldn_keys_derive(net->protocol, out->joiner_random, 16, 0, key)) return 0;
        if (ldn_aes128_gcm(key, 16, header, 12, header, 72, frame + 94, (size_t)size, payload,
                           (uint8_t *)(frame + 78), 16, 0) != 1) {
            memset(key, 0, sizeof(key));
            return 0;
        }
        memset(key, 0, sizeof(key));
    } else {
        memcpy(payload, frame + 78, (size_t)size);
    }
    memset(out, 0, sizeof(*out));
    memcpy(out->joiner_random, header + 56, 16);
    memcpy(out->name, payload, 32);
    out->app_version = (uint16_t)((payload[32] << 8) | payload[33]);
    out->platform = payload[34];
    if (net->version >= 3) {
        if (size != 868) return 0;
        const uint8_t *body = payload + 148;
        uint8_t digest[32];
        ldn_hmac_sha256(kChallengeKey, 32, body, 720, digest);
        if (memcmp(payload + 104, digest, 32) != 0) return 0;
        uint64_t ch = 0; /* little-endian */
        for (int i = 7; i >= 0; --i) ch = (ch << 8) | body[8 + i];
        if (ch != net->challenge) return 0;
        memcpy(out->nonce, body + 16, 8);
        memcpy(out->device, body + 24, 8);
        memcpy(out->extra, body + 32, 16);
    }
    return 1;
}

int ldn_host_build_response(const ldn_network_t *net, const ldn_host_request_t *req,
                            const uint8_t host_device[8], int followup, uint8_t *out, size_t cap,
                            uint8_t *work, size_t work_cap)
{
    const int payload_len = followup ? 132 : 388;
    int total = 78 + payload_len + (net->protocol == 3 ? 16 : 0);
    if ((size_t)total > cap || (size_t)payload_len > work_cap) return -1;
    uint8_t *payload = work;
    memset(payload, 0, (size_t)payload_len);
    payload[0] = net->members[0].platform;
    if (!followup) {
        uint8_t *block = payload + 132;
        block[52] = 2;
        memcpy(block + 56, req->nonce, 8);
        memcpy(block + 64, req->device, 8);
        memcpy(block + 72, host_device, 8);
        memcpy(block + 80, req->extra, 16);
        uint8_t digest[32];
        ldn_hmac_sha256(kChallengeKey, 32, block + 48, (size_t)(payload_len - 132 - 48), digest);
        memcpy(block + 4, digest, 32);
    }
    uint8_t header[72];
    memset(header, 0, sizeof(header));
    header[0] = (uint8_t)net->version;
    header[1] = (uint8_t)payload_len;
    header[3] = 1;
    header[4] = (uint8_t)(payload_len >> 8);
    header[5] = (uint8_t)(net->protocol == 3 ? 1 : 0);
    little_id(net, header + 8);
    memcpy(header + 40, net->random, 16);
    memcpy(header + 56, req->joiner_random, 16);
    memcpy(out, kAuthMagic, 6);
    memcpy(out + 6, header, 72);
    if (net->protocol == 3) {
        uint8_t key[16];
        if (!ldn_keys_derive(net->protocol, req->joiner_random, 16, 0, key)) return -1;
        int ok = ldn_aes128_gcm(key, 16, header, 12, header, 72, payload, (size_t)payload_len,
                                out + 94, out + 78, 16, 1);
        memset(key, 0, sizeof(key));
        if (ok != 1) return -1;
    } else {
        memcpy(out + 78, payload, (size_t)payload_len);
    }
    (void)b64;
    return total;
}
