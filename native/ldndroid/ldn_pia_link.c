#include "ldn_pia_link.h"

#include <string.h>

static void wb16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void wb32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint16_t bb16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static uint32_t bb32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

int ldn_pia_wrap_wt(const uint8_t *data, size_t len, uint32_t time, uint8_t clientSlot,
                    uint8_t *out, size_t cap)
{
    if (!data || !out) return -1;
    size_t total = 12 + ((len + 3) & ~(size_t)3);
    if (total > cap) return -1;
    memset(out, 0, total);
    out[0] = 0x57;
    out[1] = 0x54;
    wb16(out + 2, (uint16_t)(total - 4));
    wb32(out + 4, time);
    if (clientSlot == 0) {
        out[9] = (uint8_t)len;
    } else {
        wb32(out + 8, (uint32_t)len << (8 + 5 * clientSlot));
        out[8] = (uint8_t)len;
    }
    memcpy(out + 12, data, len);
    return (int)total;
}

int ldn_pia_wrap_ack(uint32_t sequence, uint32_t middle, uint32_t time, uint8_t out[16])
{
    if (!out) return -1;
    memset(out, 0, 16);
    out[0] = 0x57;
    out[1] = 0x4b;
    out[2] = 12;
    wb32(out + 4, sequence);
    wb32(out + 8, middle);
    wb32(out + 12, time);
    return 16;
}

int ldn_pia_wrap_connect(const uint8_t connectId[2], uint8_t out[6])
{
    if (!connectId || !out) return -1;
    out[0] = 0x57;
    out[1] = 0x43;
    out[2] = 0x02;
    out[3] = 0x00;
    out[4] = connectId[0];
    out[5] = connectId[1];
    return 6;
}

int ldn_pia_frame_parse(const uint8_t *data, size_t length, ldn_pia_frame *frame)
{
    if (!data || !frame || length < 2) return 0;
    memset(frame, 0, sizeof(*frame));
    if (data[0] != 0x57) return 0;                 /* every W frame starts with 'W' */
    switch (data[1]) {
    case 0x54: {                                   /* WT */
        if (length < 12) return 0;
        uint16_t declared = bb16(data + 2);
        if ((size_t)declared + 4 > length) return 0;
        frame->kind = LDN_PIA_FRAME_WT;
        frame->time = bb32(data + 4);
        frame->length = data[9];
        frame->data = data + 12;
        if ((size_t)12 + frame->length > length) return 0;
        return 1;
    }
    case 0x4b:                                     /* WK */
        if (length < 16) return 0;
        frame->kind = LDN_PIA_FRAME_WK;
        frame->sequence = bb32(data + 4);
        frame->middle = bb32(data + 8);
        frame->time = bb32(data + 12);
        return 1;
    case 0x43:                                     /* WC */
        if (length < 6) return 0;
        frame->kind = LDN_PIA_FRAME_WC;
        frame->connectId[0] = data[4];
        frame->connectId[1] = data[5];
        return 1;
    case 0x41:                                     /* WA: accepted */
        if (length < 4) return 0;
        frame->kind = LDN_PIA_FRAME_WA;
        frame->connectId[0] = data[2];
        frame->connectId[1] = data[3];
        frame->clientSlot = length > 4 ? data[4] : 0;
        return 1;
    case 0x44:                                     /* WD: disconnect */
        if (length < 4) return 0;
        frame->kind = LDN_PIA_FRAME_WD;
        frame->connectId[0] = data[2];
        frame->connectId[1] = data[3];
        return 1;
    default:
        return 0;
    }
}
