/* Pia message codec: a datagram body is a sequence of messages, each carrying only the
 * fields that differ from the previous one (GB-Link pia_message_encode/next, AGPL-3.0).
 *
 *   bits: bit0 flags present, bit1 size present, bit2 protocol present, bit3 skip byte
 *   then flags, then size (big-endian), then protocol, then the payload.
 * Encoding always emits the full form (0x06 or 0x07). */
#ifndef LDNDROID_LDN_PIA_MESSAGE_H
#define LDNDROID_LDN_PIA_MESSAGE_H

#include <stddef.h>
#include <stdint.h>

#define LDN_PIA_MAX_MESSAGES 16
#define LDN_PIA_MAX_BODY 2048

typedef struct {
    uint8_t protocol;
    uint8_t flags;
    int hasFlags;
    const uint8_t *payload;
    uint16_t length;
} ldn_pia_message;

typedef struct {
    const uint8_t *data;
    size_t length;
    size_t position;
    int size;
    int protocol;
    uint8_t flags;
} ldn_pia_message_iter;

/* Writes one message; returns its length, or -1 if it does not fit. */
int ldn_pia_message_encode(const ldn_pia_message *message, uint8_t *out, size_t cap);

void ldn_pia_message_iter_init(ldn_pia_message_iter *it, const uint8_t *data, size_t length);
/* Next message, or 0 at the end / on a malformed header. */
int ldn_pia_message_next(ldn_pia_message_iter *it, ldn_pia_message *out);
/* Decodes up to `max` messages, returning how many were readable. */
int ldn_pia_messages_decode(const uint8_t *data, size_t length, ldn_pia_message *out, int max);

#endif
