#include "ldn_pia_message.h"

#include <string.h>

int ldn_pia_message_encode(const ldn_pia_message *message, uint8_t *out, size_t cap)
{
    if (!message || !out || !message->payload) return -1;
    size_t need = (size_t)(message->hasFlags ? 5 : 4) + message->length;
    if (need > cap) return -1;
    size_t o = 0;
    out[o++] = (uint8_t)(message->hasFlags ? 7 : 6);
    if (message->hasFlags) out[o++] = message->flags;
    out[o++] = (uint8_t)(message->length >> 8);
    out[o++] = (uint8_t)message->length;
    out[o++] = message->protocol;
    memcpy(out + o, message->payload, message->length);
    return (int)(o + message->length);
}

void ldn_pia_message_iter_init(ldn_pia_message_iter *it, const uint8_t *data, size_t length)
{
    if (!it) return;
    it->data = data;
    it->length = length;
    it->position = 0;
    it->size = -1;
    it->protocol = -1;
    it->flags = 0;
}

int ldn_pia_message_next(ldn_pia_message_iter *it, ldn_pia_message *out)
{
    if (!it || !out || !it->data) return 0;
    const uint8_t *data = it->data;
    size_t length = it->length, i = it->position;
    if (i >= length) return 0;
    uint8_t bits = data[i++];
    if ((bits & 0xf0) != 0 || (bits == 0 && it->size < 0)) return 0;
    if (bits & 1) {
        if (i >= length) return 0;
        it->flags = data[i++];
    }
    if (bits & 2) {
        if (i + 2 > length) return 0;
        it->size = (data[i] << 8) | data[i + 1];
        i += 2;
    }
    if (bits & 4) {
        if (i >= length) return 0;
        it->protocol = data[i++];
    }
    if (bits & 8) {
        if (i >= length) return 0;
        ++i;                                       /* skipped byte */
    }
    if (it->size < 0 || it->protocol < 0 || i + (size_t)it->size > length) return 0;
    out->protocol = (uint8_t)it->protocol;
    out->flags = it->flags;
    out->hasFlags = 1;
    out->payload = data + i;
    out->length = (uint16_t)it->size;
    it->position = i + (size_t)it->size;
    return 1;
}

int ldn_pia_messages_decode(const uint8_t *data, size_t length, ldn_pia_message *out, int max)
{
    if (!data || !out || max <= 0) return 0;
    ldn_pia_message_iter it;
    ldn_pia_message_iter_init(&it, data, length);
    int count = 0;
    while (count < max && ldn_pia_message_next(&it, &out[count])) ++count;
    return count;
}
