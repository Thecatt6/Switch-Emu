/* Bridge between the room and the emulator: room datagrams <-> Pia session <-> W frames.
 *
 * Role: we host the room, so we are Pia's host (station id 1) and every console that joins
 * is a client. The emulator side speaks the adapter's W frames (ldn_pia_link) over the wire
 * protocol (kind 7 out, kind 6 in).
 *
 * Everything is counted and reported; nothing here aborts on a bad frame, so a single test
 * run shows every problem at once and the session keeps running afterwards. */
#ifndef LDNDROID_LDN_PIA_BRIDGE_H
#define LDNDROID_LDN_PIA_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int enabled;
    int running;
    void *thread;
    /* telemetry */
    int wireFrames, wireUnparsed, wireIgnored;
    int roomIn, roomInDropped;
    int sentToRoom, sentToWire, takeEmpty;
    int lastErrorCode;
    char lastError[120];
} ldn_pia_bridge;

/* Starts the bridge as the room's Pia host. `ssid` and `ourIp` come from the room (we are
 * 169.254.X.1); returns 0 on success. */
int ldn_pia_bridge_start(const uint8_t ssid[16], const char *ourIp);
/* Same, but `background` = 0 skips the thread so a test can drive ldn_pia_bridge_tick(). */
int ldn_pia_bridge_start_ex(const uint8_t ssid[16], const char *ourIp, int background);
void ldn_pia_bridge_stop(void);
int ldn_pia_bridge_running(void);

/* A datagram that arrived in the room from a station (ip + payload). */
void ldn_pia_bridge_room_in(const uint8_t ip[4], const uint8_t *data, size_t length);

/* Lets the bridge own the wire's RFU (kind 6) handler and the room's UDP-in callback. */
void ldn_pia_bridge_attach(void);

/* A W frame from the emulator (what the wire's RFU handler receives). */
void ldn_pia_bridge_wire_frame(const uint8_t *frame, size_t length);

/* Pumps once: pending payloads to the wire, queued datagrams to the room, retries. */
void ldn_pia_bridge_tick(void);

/* Test hooks: where outgoing frames/datagrams go. NULL restores the room and the wire. */
void ldn_pia_bridge_set_frame_sink(void (*fn)(const uint8_t *frame, size_t length));
void ldn_pia_bridge_set_datagram_sink(void (*fn)(const char *ip, const uint8_t *data,
                                                size_t length));

/* One status line (also fed to the wire as an event so the app can show it). */
void ldn_pia_bridge_status(char *out, size_t cap);

#endif
