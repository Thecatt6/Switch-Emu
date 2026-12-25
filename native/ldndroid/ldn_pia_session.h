/* Pia session between the emulated GBA and the room.
 *
 * Scope of this implementation (first cut, ported from GB-Link pia_link.c / pia_host.c,
 * AGPL-3.0): datagram in/out with the real envelope (ldn_pia_crypto), zstd body, message
 * codec, duplicate suppression, a resend queue for outbound datagrams, and per-reason error
 * counters. Deliberately *tolerant*: a frame that does not parse is counted and skipped, so
 * one wrong assumption never stops the session and a single test run reports every problem.
 *
 * Not yet modelled (see docs/07-m5-pia.md): the credits/K-ack schedule of the original, the
 * hold slots for out-of-order reliable frames, and peer probing rounds. They are the next
 * increment and are visible in `ldn_pia_session_status()` counters before that.
 */
#ifndef LDNDROID_LDN_PIA_SESSION_H
#define LDNDROID_LDN_PIA_SESSION_H

#include <stddef.h>
#include <stdint.h>

#include "ldn_pia_crypto.h"
#include "ldn_pia_link.h"
#include "ldn_pia_message.h"

#define LDN_PIA_MAX_MEMBERS 8
#define LDN_PIA_SEEN_RING 512
#define LDN_PIA_OUT_SLOTS 32
#define LDN_PIA_RETRY_MS 120

typedef struct {
    uint8_t ip[4];
    uint8_t mac[6];
    uint16_t id;            /* Pia station id */
    uint32_t lastHeardMs;
    int messages;
} ldn_pia_member;

typedef struct {
    uint8_t datagram[LDN_PIA_MAX_DATAGRAM];
    size_t length;
    const char *destination;   /* dotted IPv4 of the recipient (static string, see below) */
    char destinationText[16];
    uint16_t packet;
    long sentMs;
    int attempts;
} ldn_pia_outbound;

typedef struct {
    ldn_pia_crypto_t crypto;
    char ourIp[16];
    char hostIp[16];
    uint16_t ourId, hostId;
    int hostMode;               /* 1: we lead the Pia session, consoles are clients */
    uint16_t peerId;            /* station id of the peer we are talking to */
    char peerIp[16];
    uint16_t packetCounter;
    uint64_t nonce;
    uint32_t timestamp;

    ldn_pia_member members[LDN_PIA_MAX_MEMBERS];
    int memberCount;

    uint16_t seen[LDN_PIA_SEEN_RING];   /* packet ids already processed */
    int seenHead, seenCount;

    ldn_pia_outbound outbound[LDN_PIA_OUT_SLOTS];
    int outHead, outCount;

    /* delivered payloads, waiting for the emulator's link layer */
    uint8_t pending[LDN_PIA_MAX_MESSAGES][LDN_PIA_LINK_MAX];
    int pendingLength[LDN_PIA_MAX_MESSAGES];
    int pendingCount;

    /* telemetry: nothing here aborts the session, it is reported and the run continues */
    int rxDatagrams, rxDecryptFail, rxDecompressFail, rxBadMessage, rxDuplicates;
    int txDatagrams, txQueued, txRetries, txDropped;
    int rxProtocol10, rxProtocolOther, lastErrorTextSet;
    /* first protocol-10 payload seen (hex dumped once by the bridge, for the field test) */
    uint8_t firstPayload[32];
    int firstPayloadLength;
    int firstPayloadSet;
    char lastError[96];
} ldn_pia_session;

void ldn_pia_session_init(ldn_pia_session *s, const uint8_t ssid[16], const char *ourIp,
                          const char *hostIp, uint16_t ourId, uint16_t hostId);

/* A datagram from the room. Returns how many payloads were queued for the emulator; errors
 * are counted in the session instead of being returned. */
int ldn_pia_session_datagram_in(ldn_pia_session *s, const char *sourceIp, const uint8_t *data,
                                size_t length, long nowMs);

/* Queues an acknowledgement and a data datagram carrying one protocol-10 message. Returns 0
 * on success. `to` NULL targets the host. */
int ldn_pia_session_send_child(ldn_pia_session *s, const char *to, const uint8_t *payload,
                               size_t length, long nowMs);

/* Takes the next payload for the emulator; returns its length, or 0 when none is pending. */
int ldn_pia_session_take(ldn_pia_session *s, uint8_t *out, size_t cap);

/* Sends whatever is due (retries included). Returns how many datagrams were handed out;
 * each one is delivered through the callback. */
typedef void (*ldn_pia_send_fn)(const uint8_t *datagram, size_t length, const char *destination,
                                void *user);
int ldn_pia_session_pump(ldn_pia_session *s, long nowMs, ldn_pia_send_fn send, void *user);

/* One telemetry line, always the same shape (parseable by the app and by a human). */
void ldn_pia_session_status(const ldn_pia_session *s, char *out, size_t cap);

#endif
