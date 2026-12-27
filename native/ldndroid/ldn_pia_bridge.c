/* Room <-> Pia <-> W frames. See ldn_pia_bridge.h. MPL-2.0 for this file. */
#define _GNU_SOURCE
#include "ldn_pia_bridge.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ldn_pia_link.h"
#include "ldn_pia_session.h"
#include "ldn_room.h"
#include "ldn_wire.h"

static ldn_pia_bridge bridge;
static ldn_pia_session session;
static pthread_t thread;
static volatile int stopping;
static void (*frameSink)(const uint8_t *, size_t);
static void (*datagramSink)(const char *, const uint8_t *, size_t);

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void fail(int code, const char *what)
{
    bridge.lastErrorCode = code;
    snprintf(bridge.lastError, sizeof(bridge.lastError), "%s", what ? what : "?");
}

static void log_line(const char *format, ...)
{
    char line[240];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    /* one copy only: the wire prints to stdout when it is not connected */
    if (ldn_wire_active()) ldn_wire_send_line("%s", line);
    fprintf(stderr, "%s\n", line);
}

/* --- wire (emulator) side: kind 6 frames in --- */

static void on_rfu(const uint8_t *frame, size_t length)
{
    ldn_pia_frame parsed;
    int n;
    if (!bridge.running) return;
    bridge.wireFrames++;
    if (!frame || length == 0) { bridge.wireUnparsed++; return; }
    if (ldn_pia_frame_parse(frame, length, &parsed) != 1) {
        bridge.wireUnparsed++;
        fail(-1, "unparsed W frame from the emulator");
        return;
    }
    if (parsed.kind == LDN_PIA_FRAME_WT) {
        if (session.hostMode && !session.peerIp[0]) {
            /* we lead the session, so a payload can only go to a console that spoke first */
            bridge.wireIgnored++;
            fail(-4, "no console has sent a datagram yet (nothing to send to)");
            return;
        }
        n = ldn_pia_session_send_child(&session, session.peerIp[0] ? session.peerIp : NULL,
                                       parsed.data, parsed.length, now_ms());
        if (n != 0) {
            bridge.wireIgnored++;
            fail(n, "payload from the emulator not queued");
        }
    } else {
        /* WK/WC/WA/WD from the emulator: credit/ack traffic, counted but not acted on yet */
        bridge.wireIgnored++;
    }
}

void ldn_pia_bridge_wire_frame(const uint8_t *frame, size_t length) { on_rfu(frame, length); }

/* --- room side: a datagram from a station --- */

void ldn_pia_bridge_room_in(const uint8_t ip[4], const uint8_t *data, size_t length)
{
    char text[16];
    int n;
    if (!bridge.running || !ip || length == 0) { bridge.roomInDropped++; return; }
    snprintf(text, sizeof(text), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    bridge.roomIn++;
    n = ldn_pia_session_datagram_in(&session, text, data, length, now_ms());
    if (n < 0) {
        bridge.roomInDropped++;
        fail(n, "datagram rejected (see session status)");
    }
}

/* --- pump --- */

static void send_datagram(const uint8_t *datagram, size_t length, const char *destination,
                          void *user)
{
    (void)user;
    if (datagramSink) { datagramSink(destination, datagram, length); bridge.sentToRoom++; return; }
    if (ldn_room_udp_out(destination, datagram, length) == 0) bridge.sentToRoom++;
    else fail(-2, "room refused the datagram (station gone?)");
}

void ldn_pia_bridge_tick(void)
{
    static uint32_t stamp = 0x362e;
    uint8_t payload[LDN_PIA_LINK_MAX];
    uint8_t frame[LDN_PIA_LINK_MAX + 32];
    int length;

    if (!bridge.running) return;

    while ((length = ldn_pia_session_take(&session, payload, sizeof(payload))) > 0) {
        int framed = ldn_pia_wrap_wt(payload, (size_t)length, ++stamp, 0, frame, sizeof(frame));
        if (framed > 0) {
            if (frameSink) frameSink(frame, (size_t)framed);
            else ldn_wire_send_rfu(frame, (size_t)framed);
            bridge.sentToWire++;
        } else {
            fail(framed, "W frame too long for the wire");
        }
    }

    ldn_pia_session_pump(&session, now_ms(), send_datagram, NULL);
}

static void *thread_main(void *user)
{
    long lastStatus = now_ms();
    int firstShown = 0;
    (void)user;
    while (!stopping) {
        ldn_pia_bridge_tick();
        usleep(20 * 1000);
        /* a line every 10 s: during a field test the counters are the only way to know
         * whether the console is really talking Pia */
        long t = now_ms();
        if (session.firstPayloadSet && !firstShown) {
            char hex[2 * sizeof(session.firstPayload) + 1];
            int used = 0;
            firstShown = 1;
            for (int i = 0; i < session.firstPayloadLength; ++i)
                used += snprintf(hex + used, sizeof(hex) - (size_t)used, "%02x",
                                 session.firstPayload[i]);
            log_line("PIA primo payload dalla console (%d B): %s", session.firstPayloadLength, hex);
        }
        if (t - lastStatus >= 10000) {
            char status[560];
            lastStatus = t;
            ldn_pia_bridge_status(status, sizeof(status));
            log_line("PIA %s", status);
        }
    }
    return NULL;
}

int ldn_pia_bridge_start(const uint8_t ssid[16], const char *ourIp)
{
    return ldn_pia_bridge_start_ex(ssid, ourIp, 1);
}

void ldn_pia_bridge_set_frame_sink(void (*fn)(const uint8_t *, size_t)) { frameSink = fn; }
void ldn_pia_bridge_set_datagram_sink(void (*fn)(const char *, const uint8_t *, size_t))
{
    datagramSink = fn;
}

int ldn_pia_bridge_start_ex(const uint8_t ssid[16], const char *ourIp, int background)
{
    if (bridge.running) return 0;
    memset(&bridge, 0, sizeof(bridge));
    if (!ssid) { fail(-1, "no SSID"); return -1; }
    ldn_pia_session_init(&session, ssid, ourIp ? ourIp : "169.254.0.1", ourIp, 1, 1);
    session.hostMode = 1;
    bridge.enabled = 1;
    bridge.running = 1;
    stopping = 0;
    if (background) ldn_pia_bridge_attach();
    if (!background) {
        log_line("PIA bridge up (test mode): we lead (id=1) ip=%s", session.ourIp);
        return 0;
    }
    if (pthread_create(&thread, NULL, thread_main, NULL) != 0) {
        bridge.running = 0;
        fail(-3, "cannot start the bridge thread");
        return -3;
    }
    log_line("PIA bridge up: we lead (id=1) ip=%s", session.ourIp);
    return 0;
}

void ldn_pia_bridge_attach(void)
{
    ldn_wire_set_rfu_handler(on_rfu);
    ldn_room_set_udp_in(ldn_pia_bridge_room_in);
}

void ldn_pia_bridge_stop(void)
{
    if (!bridge.running) return;
    stopping = 1;
    bridge.running = 0;
    if (thread) pthread_join(thread, NULL);
    thread = 0;
    log_line("PIA bridge down: room=%d wire=%d bad=%d", bridge.roomIn, bridge.wireFrames,
             bridge.wireUnparsed);
}

int ldn_pia_bridge_running(void) { return bridge.running; }

void ldn_pia_bridge_status(char *out, size_t cap)
{
    char sessionLine[220];
    if (!out || cap == 0) return;
    ldn_pia_session_status(&session, sessionLine, sizeof(sessionLine));
    snprintf(out, cap, "PIA wire=%d bad=%d ign=%d | room=%d drop=%d | toRoom=%d toWire=%d | %s | %s",
             bridge.wireFrames, bridge.wireUnparsed, bridge.wireIgnored, bridge.roomIn,
             bridge.roomInDropped, bridge.sentToRoom, bridge.sentToWire,
             bridge.lastErrorCode ? bridge.lastError : "last=none", sessionLine);
}
