#include "ldn_pia_session.h"

#include <stdio.h>
#include <string.h>

#include "ldn_pia_link.h"

#define PIA_PROTOCOL_CHILD 10   /* payloads the GBA's relay exchanges */
#define PIA_PROTOCOL_PROBE 3    /* control/probe messages */

static void set_error(ldn_pia_session *s, const char *text)
{
    snprintf(s->lastError, sizeof(s->lastError), "%s", text);
    s->lastErrorTextSet = 1;
}

static void parse_ip(const char *text, uint8_t out[4])
{
    unsigned a = 0, b = 0, c = 0, d = 0;
    memset(out, 0, 4);
    if (!text) return;
    if (sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return;
    out[0] = (uint8_t)a;
    out[1] = (uint8_t)b;
    out[2] = (uint8_t)c;
    out[3] = (uint8_t)d;
}

void ldn_pia_session_init(ldn_pia_session *s, const uint8_t ssid[16], const char *ourIp,
                          const char *hostIp, uint16_t ourId, uint16_t hostId)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    ldn_pia_crypto_init(&s->crypto, ssid);
    snprintf(s->ourIp, sizeof(s->ourIp), "%s", ourIp ? ourIp : "169.254.0.2");
    snprintf(s->hostIp, sizeof(s->hostIp), "%s", hostIp ? hostIp : "169.254.0.1");
    s->ourId = ourId;
    s->hostId = hostId;
    s->packetCounter = 1;
    s->nonce = 1;
    s->timestamp = 0x362e;     /* the base the relay stamps on WT frames */
    s->hostMode = 0;
}

static ldn_pia_member *find_member(ldn_pia_session *s, const char *ip, int create)
{
    uint8_t address[4];
    parse_ip(ip, address);
    for (int i = 0; i < s->memberCount; ++i)
        if (!memcmp(s->members[i].ip, address, 4)) return &s->members[i];
    if (!create || s->memberCount >= LDN_PIA_MAX_MEMBERS) return NULL;
    ldn_pia_member *m = &s->members[s->memberCount++];
    memset(m, 0, sizeof(*m));
    memcpy(m->ip, address, 4);
    m->id = (uint16_t)(s->hostId + s->memberCount); /* provisional: refined by traffic */
    return m;
}

static int already_seen(ldn_pia_session *s, uint16_t packet)
{
    for (int i = 0; i < s->seenCount; ++i) {
        int index = (s->seenHead - 1 - i + LDN_PIA_SEEN_RING * 2) % LDN_PIA_SEEN_RING;
        if (s->seen[index] == packet) return 1;
    }
    return 0;
}

static void note_seen(ldn_pia_session *s, uint16_t packet)
{
    s->seen[s->seenHead] = packet;
    s->seenHead = (s->seenHead + 1) % LDN_PIA_SEEN_RING;
    if (s->seenCount < LDN_PIA_SEEN_RING) ++s->seenCount;
}

int ldn_pia_session_datagram_in(ldn_pia_session *s, const char *sourceIp, const uint8_t *data,
                                size_t length, long nowMs)
{
    if (!s || !data) return 0;
    ++s->rxDatagrams;
    uint8_t body[LDN_PIA_MAX_DATAGRAM];
    int bodyLength = ldn_pia_decrypt(&s->crypto, data, length, sourceIp, body, sizeof(body));
    if (bodyLength < 0) {
        ++s->rxDecryptFail;
        set_error(s, "datagramma non decifrabile (chiave o IP sorgente)");
        return 0;
    }
    uint16_t packet = (uint16_t)((data[10] << 8) | data[11]);
    if (already_seen(s, packet)) {
        ++s->rxDuplicates;
        return 0;
    }
    note_seen(s, packet);

    uint8_t plain[LDN_PIA_MAX_INFLATE];
    int plainLength = ldn_pia_decompress(body, (size_t)bodyLength, plain, sizeof(plain));
    if (plainLength < 0) {
        ++s->rxDecompressFail;
        set_error(s, "corpo non decomprimibile (zstd)");
        return 0;
    }

    ldn_pia_message messages[LDN_PIA_MAX_MESSAGES];
    int count = ldn_pia_messages_decode(plain, (size_t)plainLength, messages,
                                        LDN_PIA_MAX_MESSAGES);
    if (count <= 0) {
        ++s->rxBadMessage;
        set_error(s, "nessun messaggio decodificabile nel datagramma");
        return 0;
    }
    /* remember who is talking to us: the station id travels in the header */
    if (sourceIp && strcmp(sourceIp, s->ourIp)) {
        snprintf(s->peerIp, sizeof(s->peerIp), "%s", sourceIp);
        s->peerId = (uint16_t)((data[8] << 8) | data[9]);
    }
    ldn_pia_member *member = find_member(s, sourceIp, 1);
    if (member) {
        member->lastHeardMs = (uint32_t)nowMs;
        member->messages += count;
    }
    int queued = 0;
    for (int i = 0; i < count; ++i) {
        ldn_pia_message *message = &messages[i];
        if (message->protocol != PIA_PROTOCOL_CHILD) {
            ++s->rxProtocolOther;
            continue;                               /* probe/control: counted, not forwarded */
        }
        ++s->rxProtocol10;
        if (s->pendingCount >= LDN_PIA_MAX_MESSAGES) {
            set_error(s, "coda verso l'emulatore piena");
            break;
        }
        int chunk = message->length;
        if (chunk > LDN_PIA_LINK_MAX) chunk = LDN_PIA_LINK_MAX;
        memcpy(s->pending[s->pendingCount], message->payload, (size_t)chunk);
        s->pendingLength[s->pendingCount] = chunk;
        if (!s->firstPayloadSet) {
            /* the first thing the game sends is the interesting one in a field test */
            s->firstPayloadSet = 1;
            s->firstPayloadLength = chunk > (int)sizeof(s->firstPayload)
                                        ? (int)sizeof(s->firstPayload)
                                        : chunk;
            memcpy(s->firstPayload, message->payload, (size_t)s->firstPayloadLength);
        }
        ++s->pendingCount;
        ++queued;
    }
    return queued;
}

static int queue_datagram(ldn_pia_session *s, const char *destination, const uint8_t *payload,
                          size_t length, long nowMs)
{
    (void)nowMs;
    if (s->outCount >= LDN_PIA_OUT_SLOTS) {
        ++s->txDropped;
        set_error(s, "coda di uscita piena");
        return -1;
    }
    ldn_pia_outbound *slot = &s->outbound[(s->outHead + s->outCount) % LDN_PIA_OUT_SLOTS];
    memset(slot, 0, sizeof(*slot));
    uint16_t packet = s->packetCounter++;
    uint8_t message[LDN_PIA_MAX_BODY];
    ldn_pia_message m;
    memset(&m, 0, sizeof(m));
    m.protocol = PIA_PROTOCOL_CHILD;
    m.payload = payload;
    m.length = (uint16_t)length;
    m.hasFlags = 0;
    int messageLength = ldn_pia_message_encode(&m, message, sizeof(message));
    if (messageLength < 0) {
        ++s->txDropped;
        return -1;
    }
    uint8_t compressed[LDN_PIA_MAX_BODY + 16];
    int compressedLength = ldn_pia_compress_raw(message, (size_t)messageLength, compressed,
                                                sizeof(compressed));
    if (compressedLength < 0) {
        ++s->txDropped;
        return -1;
    }
    const char *to = destination;
    if (!to) to = (s->hostMode && s->peerIp[0]) ? s->peerIp : s->hostIp;
    uint16_t dst = s->hostMode ? (s->peerId ? s->peerId : 2) : s->hostId;
    int n = ldn_pia_encrypt(&s->crypto, compressed, (size_t)compressedLength, s->ourIp, dst,
                            s->ourId, packet, s->nonce++, 0x00, 0x00, slot->datagram,
                            sizeof(slot->datagram));
    if (n < 0) {
        ++s->txDropped;
        set_error(s, "cifratura del datagramma fallita");
        return -1;
    }
    slot->length = (size_t)n;
    slot->packet = packet;
    slot->sentMs = 0;      /* 0 = never sent: the next pump hands it out */
    slot->attempts = 0;
    snprintf(slot->destinationText, sizeof(slot->destinationText), "%s", to);
    slot->destination = slot->destinationText;
    ++s->outCount;
    ++s->txDatagrams;
    ++s->txQueued;
    return 0;
}

int ldn_pia_session_send_child(ldn_pia_session *s, const char *to, const uint8_t *payload,
                               size_t length, long nowMs)
{
    if (!s || !payload || length == 0) return -1;
    return queue_datagram(s, to, payload, length, nowMs);
}

int ldn_pia_session_take(ldn_pia_session *s, uint8_t *out, size_t cap)
{
    if (!s || !out || s->pendingCount <= 0) return 0;
    int length = s->pendingLength[0];
    if ((size_t)length > cap) length = (int)cap;
    memcpy(out, s->pending[0], (size_t)length);
    for (int i = 1; i < s->pendingCount; ++i) {
        memcpy(s->pending[i - 1], s->pending[i], (size_t)s->pendingLength[i]);
        s->pendingLength[i - 1] = s->pendingLength[i];
    }
    --s->pendingCount;
    return length;
}

int ldn_pia_session_pump(ldn_pia_session *s, long nowMs, ldn_pia_send_fn send, void *user)
{
    if (!s || !send) return 0;
    int handed = 0;
    for (int i = 0; i < s->outCount; ++i) {
        int index = (s->outHead + i) % LDN_PIA_OUT_SLOTS;
        ldn_pia_outbound *slot = &s->outbound[index];
        if (slot->attempts == 0 || nowMs - slot->sentMs >= LDN_PIA_RETRY_MS) {
            if (slot->attempts > 0) ++s->txRetries;
            slot->sentMs = nowMs;
            ++slot->attempts;
            send(slot->datagram, slot->length, slot->destination, user);
            ++handed;
        }
    }
    /* the queue keeps entries until the peer acknowledges; with three attempts and no ack we
     * recycle the slot so a dead peer never blocks the next frame (counted, never fatal) */
    while (s->outCount > 0) {
        ldn_pia_outbound *slot = &s->outbound[s->outHead];
        if (slot->attempts <= 3) break;
        s->outHead = (s->outHead + 1) % LDN_PIA_OUT_SLOTS;
        --s->outCount;
        ++s->txDropped;
    }
    return handed;
}

void ldn_pia_session_status(const ldn_pia_session *s, char *out, size_t cap)
{
    if (!s || !out) return;
    snprintf(out, cap,
             "rx=%d dec-fail=%d unzip-fail=%d msg-bad=%d dup=%d p10=%d other=%d | tx=%d "
             "retry=%d drop=%d | members=%d pending=%d queue=%d | last=%s",
             s->rxDatagrams, s->rxDecryptFail, s->rxDecompressFail, s->rxBadMessage,
             s->rxDuplicates, s->rxProtocol10, s->rxProtocolOther, s->txDatagrams, s->txRetries,
             s->txDropped, s->memberCount, s->pendingCount, s->outCount,
             s->lastErrorTextSet ? s->lastError : "-");
}
