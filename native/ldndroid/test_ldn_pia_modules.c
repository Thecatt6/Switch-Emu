/* Tests for the M5 modules that talk to each other: message codec, W frames, session and the
 * end-to-end path through all of them with a simulated console and a simulated emulator.
 *
 * Written to collect every failure: no check stops the run, so one pass reports all the
 * problems at once. */
#include <stdio.h>
#include <string.h>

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

/* ---------- message codec ---------- */

static void test_messages(void)
{
    const uint8_t payload[5] = {1, 2, 3, 4, 5};
    ldn_pia_message message;
    memset(&message, 0, sizeof(message));
    message.protocol = 10;
    message.payload = payload;
    message.length = sizeof(payload);

    uint8_t buffer[64];
    int n = ldn_pia_message_encode(&message, buffer, sizeof(buffer));
    check(n == 4 + (int)sizeof(payload), "message: encoded length");
    check(buffer[0] == 6, "message: header bits for size+protocol");
    check(buffer[1] == 0 && buffer[2] == 5, "message: size big-endian");
    check(buffer[3] == 10, "message: protocol byte");
    check(!memcmp(buffer + 4, payload, sizeof(payload)), "message: payload");

    /* two messages in one body: the second header only repeats what changed */
    uint8_t body[64];
    memcpy(body, buffer, (size_t)n);
    body[n] = 2;                       /* size present, protocol and flags unchanged */
    body[n + 1] = 0;
    body[n + 2] = 3;
    body[n + 3] = 9;
    body[n + 4] = 8;
    body[n + 5] = 7;
    ldn_pia_message decoded[4];
    int count = ldn_pia_messages_decode(body, (size_t)n + 6, decoded, 4);
    check(count == 2, "message: two messages decoded");
    check(count >= 1 && decoded[0].protocol == 10 && decoded[0].length == 5,
          "message: first decoded");
    check(count >= 2 && decoded[1].protocol == 10 && decoded[1].length == 3,
          "message: second inherits the protocol");
    check(count >= 2 && decoded[1].payload[0] == 9, "message: second payload");

    /* malformed input must be refused, not crash */
    uint8_t bad[4] = {0x10, 0, 0, 0};
    check(ldn_pia_messages_decode(bad, sizeof(bad), decoded, 4) == 0, "message: bad bits refused");
    uint8_t truncated[4] = {6, 0, 9, 10};   /* says 9 bytes, has none */
    check(ldn_pia_messages_decode(truncated, sizeof(truncated), decoded, 4) == 0,
          "message: truncated payload refused");
    check(ldn_pia_message_encode(&message, buffer, 4) == -1, "message: small buffer refused");
}

/* ---------- W frames ---------- */

static void test_link(void)
{
    const uint8_t child[5] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee};
    uint8_t frame[64];
    int n = ldn_pia_wrap_wt(child, sizeof(child), 0x362e0102, 0, frame, sizeof(frame));
    check(n == 12 + 8, "wt: length padded to 4 bytes");
    check(frame[0] == 0x57 && frame[1] == 0x54, "wt: magic WT");
    check(frame[2] == 0 && frame[3] == (uint8_t)(n - 4), "wt: declared length");
    check(frame[4] == 0x36 && frame[7] == 0x02, "wt: timestamp big-endian");
    check(frame[9] == 5, "wt: payload length for slot 0");
    check(!memcmp(frame + 12, child, sizeof(child)), "wt: payload");

    ldn_pia_frame parsed;
    check(ldn_pia_frame_parse(frame, (size_t)n, &parsed) == 1, "wt: parses back");
    check(parsed.kind == LDN_PIA_FRAME_WT && parsed.length == 5, "wt: kind and length");
    check(parsed.time == 0x362e0102, "wt: timestamp");
    check(!memcmp(parsed.data, child, sizeof(child)), "wt: payload matches");

    uint8_t ack[16];
    check(ldn_pia_wrap_ack(0x11223344, 0x55667788, 0x99aabbcc, ack) == 16, "wk: 16 bytes");
    check(ack[0] == 0x57 && ack[1] == 0x4b && ack[2] == 0x0c, "wk: magic and size");
    check(ldn_pia_frame_parse(ack, 16, &parsed) == 1 && parsed.kind == LDN_PIA_FRAME_WK,
          "wk: parses");
    check(parsed.sequence == 0x11223344 && parsed.middle == 0x55667788 &&
              parsed.time == 0x99aabbcc,
          "wk: fields");

    uint8_t connect[6];
    const uint8_t id[2] = {0x12, 0x34};
    check(ldn_pia_wrap_connect(id, connect) == 6, "wc: 6 bytes");
    check(ldn_pia_frame_parse(connect, 6, &parsed) == 1 && parsed.kind == LDN_PIA_FRAME_WC,
          "wc: parses");
    check(parsed.connectId[0] == 0x12 && parsed.connectId[1] == 0x34, "wc: connect id");

    uint8_t wa[5] = {0x57, 0x41, 0x12, 0x34, 0x00};
    check(ldn_pia_frame_parse(wa, sizeof(wa), &parsed) == 1 &&
              parsed.kind == LDN_PIA_FRAME_WA && parsed.clientSlot == 0,
          "wa: accepted frame");
    uint8_t wd[4] = {0x57, 0x44, 0x12, 0x34};
    check(ldn_pia_frame_parse(wd, sizeof(wd), &parsed) == 1 && parsed.kind == LDN_PIA_FRAME_WD,
          "wd: disconnect frame");
    uint8_t junk[8] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    check(ldn_pia_frame_parse(junk, sizeof(junk), &parsed) == 0, "unknown frame refused");
    check(ldn_pia_frame_parse(frame, 6, &parsed) == 0, "truncated frame refused");
}

/* ---------- session, with a simulated console ---------- */

static int sendCount;
static uint8_t lastDatagram[LDN_PIA_MAX_DATAGRAM];
static size_t lastDatagramLength;
static char lastDestination[16];

static void capture_send(const uint8_t *datagram, size_t length, const char *destination,
                         void *user)
{
    (void)user;
    ++sendCount;
    lastDatagramLength = length;
    if (length <= sizeof(lastDatagram)) memcpy(lastDatagram, datagram, length);
    snprintf(lastDestination, sizeof(lastDestination), "%s", destination ? destination : "-");
}

/* What the console would send: same crypto, one protocol-10 message. */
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
    static uint16_t packet = 90;
    return ldn_pia_encrypt(&console->crypto, compressed, (size_t)c, consoleIp, 1, 2, ++packet, 7,
                           0, 0, out, cap);
}

static void test_session(void)
{
    uint8_t ssid[16];
    for (int i = 0; i < 16; ++i) ssid[i] = (uint8_t)(0x40 + i);
    ldn_pia_session session;
    ldn_pia_session_init(&session, ssid, "169.254.73.2", "169.254.73.1", 2, 1);
    ldn_pia_session console;
    ldn_pia_session_init(&console, ssid, "169.254.73.2", "169.254.73.1", 2, 1);

    const uint8_t child[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    uint8_t datagram[LDN_PIA_MAX_DATAGRAM];
    int n = console_datagram(&console, "169.254.73.2", child, sizeof(child),
                             datagram, sizeof(datagram));
    check(n > 0, "session: console datagram built");
    int queued = ldn_pia_session_datagram_in(&session, "169.254.73.2", datagram, (size_t)n, 1000);
    check(queued == 1, "session: one payload queued for the emulator");
    check(session.rxDatagrams == 1 && session.rxDecryptFail == 0, "session: counters after one");
    check(session.memberCount == 1, "session: console registered as a member");

    uint8_t taken[LDN_PIA_LINK_MAX];
    int takenLength = ldn_pia_session_take(&session, taken, sizeof(taken));
    check(takenLength == (int)sizeof(child), "session: payload taken back");
    check(!memcmp(taken, child, sizeof(child)), "session: payload bytes match");
    check(ldn_pia_session_take(&session, taken, sizeof(taken)) == 0, "session: queue empty after");

    /* duplicate datagram: counted, not delivered twice */
    ldn_pia_session_datagram_in(&session, "169.254.73.2", datagram, (size_t)n, 1100);
    check(session.rxDuplicates == 1, "session: duplicate counted");
    check(ldn_pia_session_take(&session, taken, sizeof(taken)) == 0, "session: duplicate dropped");

    /* a wrong source address and a corrupted frame are counted and the session keeps going */
    ldn_pia_session_datagram_in(&session, "169.254.73.9", datagram, (size_t)n, 1200);
    check(session.rxDecryptFail == 1, "session: wrong source counted");
    uint8_t broken[LDN_PIA_MAX_DATAGRAM];
    memcpy(broken, datagram, (size_t)n);
    broken[LDN_PIA_HEADER] ^= 0xff;
    ldn_pia_session_datagram_in(&session, "169.254.73.2", broken, (size_t)n, 1300);
    check(session.rxDecryptFail == 2, "session: corrupted body counted");
    check(session.lastErrorTextSet == 1, "session: last error reported instead of aborting");

    /* and a good frame still works afterwards */
    int n2 = console_datagram(&console, "169.254.73.2", child, sizeof(child),
                              datagram, sizeof(datagram));
    check(ldn_pia_session_datagram_in(&session, "169.254.73.2", datagram, (size_t)n2, 1400) == 1,
          "session: still delivering after errors");

    /* outbound: the console must be able to read what we send */
    sendCount = 0;
    const uint8_t answer[4] = {0xde, 0xad, 0xbe, 0xef};
    check(ldn_pia_session_send_child(&session, "169.254.73.1", answer, sizeof(answer), 1500) == 0,
          "session: outbound queued");
    int handed = ldn_pia_session_pump(&session, 1500, capture_send, NULL);
    check(handed >= 1 && sendCount >= 1, "session: pump handed a datagram to the sender");
    check(!strcmp(lastDestination, "169.254.73.1"), "session: destination is the host");
    /* decrypt it as the console would */
    uint8_t body[LDN_PIA_MAX_DATAGRAM];
    int bodyLength = ldn_pia_decrypt(&session.crypto, lastDatagram, lastDatagramLength,
                                     session.ourIp, body, sizeof(body));
    check(bodyLength > 0, "session: our datagram decrypts");
    uint8_t inflated[LDN_PIA_MAX_INFLATE];
    int plainLength = bodyLength > 0 ? ldn_pia_decompress(body, (size_t)bodyLength, inflated,
                                                          sizeof(inflated)) : -1;
    check(plainLength > 0, "session: our datagram decompresses");
    ldn_pia_message messages[4];
    int count = plainLength > 0 ? ldn_pia_messages_decode(inflated, (size_t)plainLength, messages, 4)
                                : 0;
    check(count == 1 && messages[0].protocol == 10 && messages[0].length == 4,
          "session: our datagram carries one protocol-10 message");
    check(count == 1 && !memcmp(messages[0].payload, answer, sizeof(answer)),
          "session: our payload survives the round trip");

    char status[512];
    ldn_pia_session_status(&session, status, sizeof(status));
    check(strstr(status, "rx=") && strstr(status, "dec-fail=2") && strstr(status, "members=1"),
          "session: status line reports the counters");
}

int ldn_test_pia_modules(void)
{
    test_messages();
    test_link();
    test_session();
    return failures;
}

#ifdef LDN_TEST_STANDALONE
int main(void)
{
    int failed = ldn_test_pia_modules();
    printf(failed ? "== FAILURES: %d ==\n" : "== ALL OK ==\n", failed);
    return failed ? 1 : 0;
}
#endif
