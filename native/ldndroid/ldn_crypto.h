/* Minimal, dependency-free crypto for the LDN key ladder and advertisement/
 * authentication protocol: AES-128 (ECB encrypt+decrypt, CTR), SHA-256,
 * HMAC-SHA256 and AES-128-GCM. Derived from GB-Link (AGPL-3.0). */
#ifndef LDN_CRYPTO_H
#define LDN_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

void ldn_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
void ldn_hmac_sha256(const uint8_t *key, size_t key_len, const uint8_t *data, size_t len,
                     uint8_t out[32]);

void ldn_aes128_expand(const uint8_t key[16], uint8_t roundkeys[176]);
/* ECB on one block; dec=0 encrypt, dec=1 decrypt (pia_ecb semantics). */
void ldn_aes128_ecb(const uint8_t in[16], const uint8_t key[16], uint8_t out[16], int dec);
void ldn_aes128_ctr(const uint8_t *key, const uint8_t counter[16], const uint8_t *in, size_t len,
                    uint8_t *out);
/* AES-128-GCM. enc=1 encrypt (tag written), enc=0 decrypt+verify (0 on tag mismatch).
 * Tag precedes or follows the ciphertext depending on the caller's buffers. */
int ldn_aes128_gcm(const uint8_t *key, size_t key_len, const uint8_t *nonce, size_t nonce_len,
                   const uint8_t *aad, size_t aad_len, const uint8_t *in, size_t in_len,
                   uint8_t *out, uint8_t *tag, size_t tag_len, int enc);

#endif
