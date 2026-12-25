/* ldndroid: derived from GB-Link/GB-Link-Switch-LDN firmware/common/ldn_wire.c (AGPL-3.0).
 * Adapted to the socket transport (transport.h); ESP-IDF hooks removed. Changes marked
 * with "ldndroid:" comments. */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ldn_wire.h"
#include "transport.h"

/* ldndroid: the ESP32 firmware identifies the chip in the hello line; we are the phone. */
#define LDND_TARGET "android"

/* ldndroid: the room thread and the serial loop both emit frames — serialise them. */
static pthread_mutex_t sWireLock = PTHREAD_MUTEX_INITIALIZER;
static void wire_lock_init(void)
{
    static int done;
    if (!done) {
        pthread_mutexattr_t attribute;
        pthread_mutexattr_init(&attribute);
        pthread_mutexattr_settype(&attribute, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&sWireLock, &attribute);
        done = 1;
    }
}

#define MAX_FRAME 3200   /* the longest line is an advertisement dump, about 3.1 KB */
static bool active;
static uint32_t session, request;
static uint8_t input[MAX_FRAME + 32];
static size_t used;
static bool overflow;

static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1)));
    }
    return ~crc;
}
static uint32_t get32(const uint8_t *p)
{ return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t n)
{ for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(n >> (8 * i)); }

static void send_frame(uint8_t kind, const uint8_t *payload, size_t length);
static void feed_frame(uint8_t value, void (*dispatch)(const char *));

static void send_frame(uint8_t kind, const uint8_t *payload, size_t length)
{
    static uint8_t frame[MAX_FRAME], encoded[MAX_FRAME + 32];
    if (length > MAX_FRAME - 16) return;
    wire_lock_init();
    pthread_mutex_lock(&sWireLock);
    frame[0] = 1; frame[1] = kind;
    put32(frame + 2, request); put32(frame + 6, session);
    frame[10] = length & 255; frame[11] = length >> 8;
    memcpy(frame + 12, payload, length);
    put32(frame + 12 + length, crc32(frame, 12 + length));
    size_t out = 1, code_at = 0;
    uint8_t code = 1;
    for (size_t i = 0; i < length + 16; ++i) {
        if (!frame[i]) { encoded[code_at] = code; code_at = out++; code = 1; }
        else {
            encoded[out++] = frame[i];
            if (++code == 255) { encoded[code_at] = code; code_at = out++; code = 1; }
        }
    }
    encoded[code_at] = code; encoded[out++] = 0;
    bridge_transport_write(encoded, out);
    pthread_mutex_unlock(&sWireLock);
}

static void (*rfu_handler)(const uint8_t *, size_t);

void ldn_wire_set_rfu_handler(void (*handler)(const uint8_t *, size_t)) { rfu_handler = handler; }

void ldn_wire_send_rfu(const uint8_t *frame, size_t length)
{
    wire_lock_init();
    pthread_mutex_lock(&sWireLock);
    if (!active) {
        pthread_mutex_unlock(&sWireLock);
        return;
    }
    const uint32_t saved = request;
    request = 0;
    send_frame(6, frame, length);
    request = saved;
    pthread_mutex_unlock(&sWireLock);
}

/* ldndroid: a room-member datagram to the game (kind 5: IPv4 + payload, event). */
void ldn_wire_send_udp(const uint8_t ip[4], const uint8_t *data, size_t length)
{
    wire_lock_init();
    if (length > 1472) return;
    uint8_t payload[4 + 1472];
    memcpy(payload, ip, 4);
    memcpy(payload + 4, data, length);
    pthread_mutex_lock(&sWireLock);
    if (!active) {
        pthread_mutex_unlock(&sWireLock);
        return;
    }
    const uint32_t saved = request;
    request = 0;
    send_frame(5, payload, 4 + length);
    request = saved;
    pthread_mutex_unlock(&sWireLock);
}

bool ldn_wire_active(void) { return active; }
void ldn_wire_session(uint32_t value) { session = value; }

/* ldndroid: like the firmware's asynchronous prints (a quiet request id is what makes the
 * frame an EVENT for the mGBA host, e.g. LDN_ROOM lines). */
void ldn_wire_send_line(const char *format, ...)
{
    wire_lock_init();
    char line[600];
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    pthread_mutex_lock(&sWireLock);
    if (n < 0 || (size_t) n >= sizeof(line)) {
        pthread_mutex_unlock(&sWireLock);
        return;
    }
    if (!active) {
        printf("%s\n", line);
        pthread_mutex_unlock(&sWireLock);
        return;
    }
    const uint32_t saved = request;
    request = 0;
    ldn_wire_printf("%s\n", line);
    request = saved;
    pthread_mutex_unlock(&sWireLock);
}

void ldn_wire_enable(void)
{
    active = true;
    /* New host connection: session 0 until LDN_BEGIN. */
    session = 0;
    /* ldndroid: the firmware silences ESP-IDF logging here; nothing to silence on a socket. */
    const uint8_t zero = 0;
    bridge_transport_write(&zero, 1);
    ldn_wire_printf("LDN_HELLO 1 %s dynamic-session,scan,auth,udp 1472\n", LDND_TARGET);
}

int ldn_wire_printf(const char *format, ...)
{
    wire_lock_init();
    pthread_mutex_lock(&sWireLock);
    va_list ap; va_start(ap, format);
    if (!active) { int n = vprintf(format, ap); va_end(ap); pthread_mutex_unlock(&sWireLock); return n; }
    static char line[MAX_FRAME - 16];
    int n = vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    if (n < 0 || (size_t) n >= sizeof(line)) { pthread_mutex_unlock(&sWireLock); return -1; }
    while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    if (!strncmp(line, "LDN_DATAGRAM ", 13)) {
        unsigned a, b, c, d; int offset = 0;
        if (sscanf(line + 13, "%u.%u.%u.%u %n", &a, &b, &c, &d, &offset) != 4) {
            pthread_mutex_unlock(&sWireLock);
            return -1;
        }
        static uint8_t data[1476];
        data[0] = a; data[1] = b; data[2] = c; data[3] = d;
        const char *hex = line + 13 + offset;
        size_t count = strlen(hex) / 2;
        if (count > 1472) { pthread_mutex_unlock(&sWireLock); return -1; }
        for (size_t i = 0; i < count; ++i) {
            char value[3] = {hex[2 * i], hex[2 * i + 1], 0};
            data[4 + i] = (uint8_t)strtoul(value, NULL, 16);
        }
        send_frame(5, data, count + 4);
    } else send_frame(request ? 2 : 3, (uint8_t *)line, n);
    pthread_mutex_unlock(&sWireLock);
    return n;
}

static uint32_t s_bad_frames;

uint32_t ldn_wire_bad_frames(void) { return s_bad_frames; }

void ldn_wire_feed(uint8_t value, void (*dispatch)(const char *))
{
    wire_lock_init();
    pthread_mutex_lock(&sWireLock);
    feed_frame(value, dispatch);
    pthread_mutex_unlock(&sWireLock);
}

static void feed_frame(uint8_t value, void (*dispatch)(const char *))
{
    if (value) {
        if (used < sizeof(input)) input[used++] = value; else overflow = true;
        return;
    }
    if (!used) return;
    if (overflow) { used = 0; overflow = false; ++s_bad_frames; return; }
    static uint8_t frame[MAX_FRAME];
    size_t read = 0, out = 0;
    while (read < used) {
        uint8_t code = input[read++];
        size_t needed = code - 1 + (code != 255 && read + code - 1 < used ? 1 : 0);
        if (!code || read + code - 1 > used || out + needed > sizeof(frame)) { used = 0; ++s_bad_frames; return; }
        for (int i = 1; i < code; ++i) frame[out++] = input[read++];
        if (code != 255 && read < used) frame[out++] = 0;
    }
    used = 0;
    if (out < 16 || frame[0] != 1 || out != (size_t)(frame[10] | frame[11] << 8) + 16 ||
        get32(frame + out - 4) != crc32(frame, out - 4)) { ++s_bad_frames; return; }
    request = get32(frame + 2);
    const uint32_t incoming_session = get32(frame + 6);
    const size_t length = out - 16;
    static char command[3016];
    if (frame[1] == 1 && request && length < sizeof(command) && !memchr(frame + 12, 0, length) &&
        !memchr(frame + 12, '\r', length) && !memchr(frame + 12, '\n', length)) {
        memcpy(command, frame + 12, length); command[length] = 0;
    } else if (frame[1] == 4 && length >= 4 && length <= 1476) {
        int start = snprintf(command, sizeof(command), "LDN_UDP %u.%u.%u.%u ", frame[12], frame[13], frame[14], frame[15]);
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 4; i < length; ++i) {
            command[start++] = hex[frame[12 + i] >> 4]; command[start++] = hex[frame[12 + i] & 15];
        }
        command[start] = 0;
    } else if (frame[1] == 7 && length) {
        if (rfu_handler) rfu_handler(frame + 12, length);
        request = 0; return;
    } else { request = 0; return; }
    if (incoming_session != session && strcmp(command, "LDN_HELLO") && strncmp(command, "LDN_BEGIN ", 10))
        ldn_wire_printf("LDN_ERROR STALE_SESSION\n");
    else dispatch(command);
    if (request) ldn_wire_printf("LDN_DONE\n");
    /* ldndroid: the firmware re-applies the UART baud here; a socket has no baud. */
    request = 0;
}
