/* Framing toward the emulator: the adapter's "W" frames.
 *
 * The GBA relay speaks short binary frames (GB-Link pia_link.c, AGPL-3.0):
 *   WT 57 54  len(u16, frame-4)  time(u32)  lengths...  data       — one child frame
 *   WK 57 4b  0c  sequence(u32)  middle(u32)  time(u32)           — acknowledgement
 *   WC 57 43  02 00  connect id (2 bytes)                         — connect request
 *   WA <connect id> <client slot>                                 — accepted
 *   WD <connect id>                                               — disconnect
 * The lengths word packs one byte of length per client slot: slot 0 sits at offset 9, the
 * others share a shifted word at offset 8. */
#ifndef LDNDROID_LDN_PIA_LINK_H
#define LDNDROID_LDN_PIA_LINK_H

#include <stddef.h>
#include <stdint.h>

#define LDN_PIA_LINK_MAX 128

typedef enum {
    LDN_PIA_FRAME_UNKNOWN = 0,
    LDN_PIA_FRAME_WT,
    LDN_PIA_FRAME_WK,
    LDN_PIA_FRAME_WC,
    LDN_PIA_FRAME_WA,
    LDN_PIA_FRAME_WD,
} ldn_pia_frame_kind;

typedef struct {
    ldn_pia_frame_kind kind;
    uint32_t time;            /* WT/WK */
    uint32_t sequence;        /* WK */
    uint32_t middle;          /* WK */
    uint8_t connectId[2];     /* WC/WA/WD */
    uint8_t clientSlot;       /* WA */
    const uint8_t *data;      /* WT payload (not padded) */
    uint16_t length;          /* WT payload length */
} ldn_pia_frame;

/* WT: one child frame, padded to 4 bytes. Returns the frame length, or -1. */
int ldn_pia_wrap_wt(const uint8_t *data, size_t len, uint32_t time, uint8_t clientSlot,
                    uint8_t *out, size_t cap);
/* WK: acknowledgement. Always 16 bytes. */
int ldn_pia_wrap_ack(uint32_t sequence, uint32_t middle, uint32_t time, uint8_t out[16]);
/* WC: connect request (6 bytes). */
int ldn_pia_wrap_connect(const uint8_t connectId[2], uint8_t out[6]);

/* Parses a frame coming from the emulator. Returns 1 and fills `frame`, or 0 when the frame
 * is not a W frame we understand (the caller counts it and moves on). */
int ldn_pia_frame_parse(const uint8_t *data, size_t length, ldn_pia_frame *frame);

#endif
