/* Tests for the Pia bridge: room datagrams in, W frames out to the emulator, and the answer
 * back to the console. Runs without radio, root or a thread: the sinks stand in for the room
 * and the wire. Like the other module tests, it never stops at the first failure. */
#include <stdio.h>
#include <string.h>

#include "ldn_pia_bridge.h"
#include "ldn_pia_crypto.h"
#include "ldn_pia_link.h"
#include "ldn_pia_message.h"
#include "ldn_pia_session.h"

static int failures;

static void check(int condition, const char *what)
{
    if (!condition) {
        printf("FAIL %s\n", what);
        ++failures;
    } else {
        printf("ok %s\n", what);
    }
}

static int frames, datagrams;
static uint8_t frame[256];
static size_t frameLength;
static uint8_t datagram[LDN_PIA_MAX_DATAGRAM];
static size_t datagramLength;
static char destination[16];

static void sink_frame(const uint8_t *bytes, size_t length)
{
    ++frames;
    frameLength = length;
    if (length <= sizeof(frame)) memcpy(frame, bytes, length);
}

static void sink_datagram(const char *ip, const uint8_t *bytes, size_t length)
{
    ++datagrams;
    datagramLength = length;
    if (length <= sizeof(datagram)) memcpy(datagram, bytes, length);
    snprintf(destination, sizeof(destination), "%s", ip ? ip : "-");
}

/* What the console sends: its own Pia envelope around one protocol-10 message. */
static int console_datagram(ldn_pia_session *console, const char *consoleIp,
                            const uint8_t *payload, size_t length, uint8_t *out, size_t cap)
{
    ldn_pia_message message;
    memset(&message, 0, sizeof(message));
    message.protocol = 10;
    message.payload = payload;
    message.length = (uint16_t)length;
    uint8_t body[LDN_PIA_MAX_BODY];
    int n = ldn_pia_message_encode(&message, body, sizeof(body));
    if (n < 0) return -1;
    uint8_t compressed[LDN_PIA_MAX_BODY + 16];
    int c = ldn_pia_compress_raw(body, (size_t)n, compressed, sizeof(compressed));
    if (c < 0) return -1;
    static uint16_t packet = 300;
    return ldn_pia_encrypt(&console->crypto, compressed, (size_t)c, consoleIp, 1, 2, ++packet, 9,
                           0, 0, out, cap);
}

int ldn_test_pia_bridge(void)
{
    uint8_t ssid[16];
    for (int i = 0; i < 16; ++i) ssid[i] = (uint8_t)(0x70 + i);

    ldn_pia_bridge_set_frame_sink(sink_frame);
    ldn_pia_bridge_set_datagram_sink(sink_datagram);
    check(ldn_pia_bridge_start_ex(ssid, "169.254.90.1", 0) == 0, "bridge: starts without threads");
    check(ldn_pia_bridge_running() == 1, "bridge: reports running");

    ldn_pia_session console;
    ldn_pia_session_init(&console, ssid, "169.254.90.2", "169.254.90.1", 2, 1);

    /* the console talks: its payload must reach the emulator as a W data frame */
    const uint8_t child[5] = {0xa0, 0xa1, 0xa2, 0xa3, 0xa4};
    uint8_t incoming[LDN_PIA_MAX_DATAGRAM];
    int n = console_datagram(&console, "169.254.90.2", child, sizeof(child), incoming,
                             sizeof(incoming));
    check(n > 0, "bridge: console datagram built");

    frames = 0;
    const uint8_t consoleIp[4] = {169, 254, 90, 2};
    ldn_pia_bridge_room_in(consoleIp, incoming, (size_t)n);
    ldn_pia_bridge_tick();
    check(frames == 1, "bridge: one W frame out to the emulator");
    ldn_pia_frame parsed;
    memset(&parsed, 0, sizeof(parsed));
    check(ldn_pia_frame_parse(frame, frameLength, &parsed) == 1, "bridge: that frame parses back");
    check(parsed.kind == LDN_PIA_FRAME_WT, "bridge: it is a data frame");
    check(parsed.length == sizeof(child) && !memcmp(parsed.data, child, sizeof(child)),
          "bridge: payload survived room -> emulator");

    /* the emulator answers: the console must be able to read it */
    const uint8_t answer[3] = {0x11, 0x22, 0x33};
    uint8_t emulatorFrame[128];
    int framed = ldn_pia_wrap_wt(answer, sizeof(answer), 0x1234, 0, emulatorFrame,
                                 sizeof(emulatorFrame));
    check(framed > 0, "bridge: emulator frame built");
    datagrams = 0;
    ldn_pia_bridge_wire_frame(emulatorFrame, (size_t)framed);
    ldn_pia_bridge_tick();
    check(datagrams >= 1, "bridge: a datagram goes out to the console");
    check(!strcmp(destination, "169.254.90.2"), "bridge: addressed to the console");

    uint8_t body[LDN_PIA_MAX_DATAGRAM];
    int bodyLength = ldn_pia_decrypt(&console.crypto, datagram, datagramLength, "169.254.90.1",
                                     body, sizeof(body));
    check(bodyLength > 0, "bridge: console can decrypt it");
    uint8_t inflated[LDN_PIA_MAX_INFLATE];
    int plain = bodyLength > 0 ? ldn_pia_decompress(body, (size_t)bodyLength, inflated,
                                                    sizeof(inflated))
                               : -1;
    ldn_pia_message messages[4];
    int count = plain > 0 ? ldn_pia_messages_decode(inflated, (size_t)plain, messages, 4) : 0;
    check(count == 1 && messages[0].length == sizeof(answer) &&
              !memcmp(messages[0].payload, answer, sizeof(answer)),
          "bridge: payload survived emulator -> room");

    /* a junk frame is counted and the bridge keeps going */
    const uint8_t junk[6] = {'Z', 'Z', 1, 2, 3, 4};
    ldn_pia_bridge_wire_frame(junk, sizeof(junk));
    char status[600];
    ldn_pia_bridge_status(status, sizeof(status));
    check(strstr(status, "bad=1") != NULL, "bridge: junk frame counted, not fatal");
    check(strstr(status, "toWire=1") != NULL && strstr(status, "room=1") != NULL,
          "bridge: status line reports both directions");

    ldn_pia_bridge_stop();
    check(ldn_pia_bridge_running() == 0, "bridge: stops cleanly");

    /* a second start after stop must work (the daemon restarts the room on reconnect) */
    check(ldn_pia_bridge_start_ex(ssid, "169.254.90.1", 0) == 0, "bridge: restarts after stop");
    ldn_pia_bridge_stop();

    ldn_pia_bridge_set_frame_sink(NULL);
    ldn_pia_bridge_set_datagram_sink(NULL);
    return failures;
}

#ifdef LDN_TEST_STANDALONE
int main(void)
{
    int failed = ldn_test_pia_bridge();
    printf(failed ? "== FAILURES: %d ==\n" : "== ALL OK ==\n", failed);
    return failed ? 1 : 0;
}
#endif
