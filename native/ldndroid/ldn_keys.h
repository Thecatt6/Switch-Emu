/* LDN key ladder and room cryptography — port of GB-Link ldn_keys.c/ldn_host.c
 * (AGPL-3.0) to plain Linux/Android C. Keys come from mGBA over the serial KEYS
 * command (prod.keys values) and are never logged. */
#ifndef LDN_KEYS_H
#define LDN_KEYS_H

#include <stddef.h>
#include <stdint.h>

#define LDN_MAX_MEMBERS 8
#define LDN_MAX_APP_DATA 384

typedef struct {
    uint8_t mac[6];
    char ip[16];
    char name[33];
    uint8_t index;
    uint8_t platform; /* 0 a Switch, 1 a Switch 2 */
} ldn_member_t;

typedef struct {
    int protocol, version, channel, security, policy, app_version, maximum;
    uint8_t id[32], ssid[16], random[16], host[6];
    uint64_t communication_id, challenge;
    uint8_t app_data[LDN_MAX_APP_DATA];
    int app_data_len;
    ldn_member_t members[LDN_MAX_MEMBERS];
    int member_count;
} ldn_network_t;

/* prod.keys material, stored once and never read back. */
int ldn_keys_store(const char *name, const uint8_t value[16]); /* 0 ok, -1 unknown name */
void ldn_keys_status(int *kek, int *gen, int *master00, int *master12);
/* Forgets every stored key (self-tests hand the keyring back empty). */
void ldn_keys_clear(void);
int ldn_keys_supports(int protocol);

/* LDN key ladder: master -> kek -> seed -> gen -> SHA256(data). */
int ldn_keys_derive(int protocol, const uint8_t *data, size_t len, int advertise, uint8_t out[16]);
/* CCMP key of the room's Wi-Fi network. */
int ldn_keys_network(const ldn_network_t *net, uint8_t out[16]);
/* data/Wi-Fi key of a session: derived from the server random and the room password */
int ldn_keys_data_key(const uint8_t serverRandom[16], const uint8_t *password, size_t passwordLen,
                      int protocol, uint8_t out[16]);
/* plaintext of an advertisement, or 0 when it cannot be read */
size_t ldn_advert_plain(const uint8_t *body, size_t len, uint8_t *out, size_t cap);

/* Advertisement encoding (protocol 3, version 4) — the action-frame body. */
int ldn_advert_encode(const ldn_network_t *net, const uint8_t nonce4[4], uint8_t *out, size_t cap,
                      uint8_t *work, size_t work_cap);
/* Same, choosing the encryption type advertised in the header: 3 = AES-GCM (default, what
 * GB-Link sends), 1 = plain. A title that never enabled AES-GCM may only accept 1. */
int ldn_advert_encode_ex(const ldn_network_t *net, const uint8_t nonce4[4], int encType,
                         uint8_t *out, size_t cap, uint8_t *work, size_t work_cap);

/* Decodes an advertisement body captured from a console (the action-frame body, starting at the
 * vendor category byte) into a human-readable report: session info, and with the real keys the
 * participant list and the application data. This is how our own advertisement gets compared
 * with a real one. Returns 1 on success, 0 when the body is not an LDN advertisement. */
int ldn_advert_decode_report(const uint8_t *body, size_t len, char *out, size_t cap);

/* Host authentication (protocol 3): parse a join request, build the response. */
typedef struct {
    char name[33];
    uint16_t app_version;
    uint8_t platform;
    uint8_t joiner_random[16];
    uint8_t nonce[8], device[8], extra[16];
} ldn_host_request_t;

int ldn_host_parse_request(const ldn_network_t *net, const uint8_t *frame, size_t len,
                           ldn_host_request_t *out, uint8_t *work, size_t work_cap);
/* followup=0 -> 388-byte challenge response; returns length or -1. */
int ldn_host_build_response(const ldn_network_t *net, const ldn_host_request_t *req,
                            const uint8_t host_device[8], int followup, uint8_t *out, size_t cap,
                            uint8_t *work, size_t work_cap);

#endif
