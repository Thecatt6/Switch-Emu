#include "ldn_room.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "ldn_keys.h"
#include "wifi.h"
static void copy_source_mac(const uint8_t fallback[6], uint8_t out[6]);

#define PIA_PORT 12345
#define HOSTAPD_CONF "/data/local/tmp/ldn-hostapd.conf"
#define HOSTAPD_LOG "/data/local/tmp/ldn-hostapd.log"
#define ASSOC_TIMEOUT_MS 15000
#define ADVERT_MS 100

static const uint8_t kBroadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

typedef struct {
    uint8_t mac[6];
    char ip[16];
    char name[33];
    uint8_t index;
    uint8_t platform;
    int authenticated;
    int leased;          /* got a DHCP lease: a test device, not an LDN participant */
    long assocMs;
} RoomMember;

static struct {
    int running;
    pthread_t thread;
    pid_t hostapdPid;
    int udpFd, pktFd, dhcpFd, ifIndex;
    uint8_t apMac[6], ssid[16], id[32], random[16], ccmpKey[16], device[8];
    uint64_t challenge;
    int channel, appVersion, maximum, subnet;
    char ip[16], hostName[33];
    uint32_t advNonce;
    int advType, addr3Broadcast, ldnVersion, advTxMonitor, advTxVendor;
    int visible;         /* broadcast the SSID: easier for phone tests, hidden for a Switch */
    long lastStatusMs;
    unsigned advOk, advFail;   /* advertisement frames accepted/rejected by the driver */
    int debugDumps;            /* hex dumps of unparsable auth frames (max 3) */
    long hostapdLogPos;        /* how far we have read hostapd's log */
    long lastHpPollMs;
    uint8_t adv[1536];
    size_t advLen;
    uint8_t appData[LDN_MAX_APP_DATA];
    int appDataLen;
    ldn_network_t net;      /* rebuilt on membership changes */
    RoomMember members[LDN_MAX_MEMBERS];
    int memberCount;
    void (*onEvent)(const char *);
    void (*onUdpIn)(const uint8_t ip[4], const uint8_t *data, size_t len);
} room;

/* ---------------- helpers ---------------- */

static long nowMs(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void emit(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void emit(const char *fmt, ...)
{
    char line[600];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    if (room.onEvent) room.onEvent(line);
    else printf("%s\n", line);
}

static int macText(const char *path, uint8_t out[6])
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    unsigned b[6];
    int ok = fscanf(f, "%02x:%02x:%02x:%02x:%02x:%02x",
                    &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6;
    fclose(f);
    if (ok)
        for (int i = 0; i < 6; ++i) out[i] = (uint8_t)b[i];
    return ok;
}

static int rand_bytes(uint8_t *out, size_t n)
{
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return -1;
    size_t got = fread(out, 1, n, f);
    fclose(f);
    return got == n ? 0 : -1;
}

static uint16_t rand16(void)
{
    uint8_t b[2];
    if (rand_bytes(b, 2)) return (uint16_t)(nowMs() & 0xffff);
    return (uint16_t)((b[0] << 8) | b[1]);
}

static void hex16(const uint8_t in[16], char out[33])
{
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 16; ++i) {
        out[2 * i] = hex[in[i] >> 4];
        out[2 * i + 1] = hex[in[i] & 15];
    }
    out[32] = 0;
}

static void wb64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (56 - 8 * i));
}

static int run_cmd(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int run_cmd(const char *fmt, ...)
{
    char cmd[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, args);
    va_end(args);
    return system(cmd);
}

/* Rebuild the advertised network (host = member 0, then authenticated members). */
static void rebuild_net(void)
{
    ldn_network_t *n = &room.net;
    memset(n, 0, sizeof(*n));
    n->protocol = 3;
    n->version = room.ldnVersion ? room.ldnVersion : 4;
    n->channel = room.channel;
    n->security = 1;
    n->policy = 0;
    n->app_version = room.appVersion;
    n->maximum = room.maximum;
    n->challenge = room.challenge;
    memcpy(n->id, room.id, 32);
    memcpy(n->ssid, room.ssid, 16);
    memcpy(n->random, room.random, 16);
    memcpy(n->host, room.apMac, 6);
    /* the id carries the communication id big-endian in its first 8 bytes */
    n->communication_id = 0;
    for (int i = 0; i < 8; ++i) n->communication_id = (n->communication_id << 8) | room.id[i];
    if (room.appDataLen > 0) memcpy(n->app_data, room.appData, (size_t)room.appDataLen);
    n->app_data_len = room.appDataLen;
    ldn_member_t *h = &n->members[0];
    memcpy(h->mac, room.apMac, 6);
    snprintf(h->ip, sizeof(h->ip), "%s", room.ip);
    snprintf(h->name, sizeof(h->name), "%s", room.hostName);
    h->index = 0;
    h->platform = 0;
    n->member_count = 1;
    for (int i = 0; i < room.memberCount; ++i) {
        if (!room.members[i].authenticated) continue;
        ldn_member_t *m = &n->members[n->member_count++];
        memcpy(m->mac, room.members[i].mac, 6);
        snprintf(m->ip, sizeof(m->ip), "%s", room.members[i].ip);
        snprintf(m->name, sizeof(m->name), "%s", room.members[i].name);
        m->index = room.members[i].index;
        m->platform = room.members[i].platform;
    }
}

static void reencode(void)
{
    rebuild_net();
    uint8_t nonce4[4];
    ++room.advNonce;
    nonce4[0] = (uint8_t)(room.advNonce >> 24);
    nonce4[1] = (uint8_t)(room.advNonce >> 16);
    nonce4[2] = (uint8_t)(room.advNonce >> 8);
    nonce4[3] = (uint8_t)room.advNonce;
    static uint8_t work[1536];
    int n = ldn_advert_encode_ex(&room.net, nonce4, room.advType, room.adv, sizeof(room.adv), work,
                                 sizeof(work));
    room.advLen = n > 0 ? (size_t)n : 0;
    /* switchbrew 23.5.0: ldn's SendActionFrame accepts 0x1..0x500 bytes; the driver adds
     * our 24-byte 802.11 header, so the room must stay under that or it is dropped */
    if (room.advLen && 24 + room.advLen > 0x500) {
        emit("LDN_ROOM_ERROR ADV_TOO_LONG %zu bytes (max %d) — ridurre app_data",
             room.advLen, 0x500 - 24);
        room.advLen = 0;
    }
}

/* ---------------- hostapd ---------------- */

static const char *find_hostapd(void)
{
    static const char *candidates[] = {"/data/local/tmp/ldndroid-hostapd", "/data/local/tmp/hostapd",
                                       NULL};
    for (int i = 0; candidates[i]; ++i)
        if (access(candidates[i], X_OK) == 0) return candidates[i];
    return NULL;
}

static int write_hostapd_config(void)
{
    char ssidHex[33];
    hex16(room.ssid, ssidHex);
    FILE *conf = fopen(HOSTAPD_CONF, "w");
    if (!conf) return -errno;
    fprintf(conf, "interface=wlan0\n");
    fprintf(conf, "driver=nl80211\n");
    fprintf(conf, "ssid=%s\n", ssidHex);
    fprintf(conf, "channel=%d\n", room.channel);
    fprintf(conf, "hw_mode=g\n");
    fprintf(conf, "auth_algs=1\n");
    /* OPEN SYSTEM, no WPA: kinnay/LDN — a Switch joins "using the open system
     * authentication method", then performs the LDN auth (0x88b7, encrypted at
     * LDN-payload level with the M4 key ladder) and speaks normal UDP. GB-Link
     * fakes a WPA2 IE only to satisfy the ESP-IDF supplicant; a real 4-way would
     * never complete because the Switch's LDN stack does not do EAPOL. */
    /* a Switch's room beacon carries a zeroed SSID; for phone tests --visible helps */
    fprintf(conf, "ignore_broadcast_ssid=%d\n", room.visible ? 0 : 1);
    fprintf(conf, "beacon_int=100\n");
    fprintf(conf, "ieee80211n=0\n");            /* 802.11b/g, no HT elements */
    fprintf(conf, "wmm_enabled=0\n");
    fclose(conf);
    return 0;
}

/* A previous run killed with Ctrl+C (or a closed Termux session) can leave its hostapd
 * holding wlan0 with the old config — the room then "disappears" for later runs.
 * Only processes whose command line contains our own config path match. */
static void kill_stale_hostapd(void)
{
    if (run_cmd("pkill -f '%s' 2>/dev/null", HOSTAPD_CONF) != 0) {
        /* no pkill on this toybox: walk /proc */
        run_cmd("for d in /proc/[0-9]*; do [ -r $d/cmdline ] || continue; "
                "tr '\\0' ' ' < $d/cmdline 2>/dev/null | grep -q '%s' && "
                "kill ${d#/proc/} 2>/dev/null; done 2>/dev/null; true", HOSTAPD_CONF);
    }
    usleep(400 * 1000);
}

static int launch_hostapd(void)
{
    const char *bin = find_hostapd();
    if (!bin) {
        emit("LDN_ROOM_ERROR NO_HOSTAPD");
        return -ENOENT;
    }
    kill_stale_hostapd();
    unlink(HOSTAPD_LOG); /* no stale content: the new run starts from a clean file */
    pid_t pid = fork();
    if (pid == 0) {
        int log = open(HOSTAPD_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (log >= 0) {
            dup2(log, 1);
            dup2(log, 2);
            close(log);
        }
        setenv("LD_LIBRARY_PATH", "/vendor/lib64:/vendor/lib64/hw", 1);
        execl(bin, "hostapd", "-dd", HOSTAPD_CONF, (char *) NULL);
        _exit(127);
    }
    if (pid < 0) return -errno;
    room.hostapdPid = pid;
    for (int i = 0; i < 150; ++i) {
        usleep(100 * 1000);
        if (kill(pid, 0) != 0) {
            emit("LDN_ROOM_ERROR HOSTAPD died early — ultime righe di %s:", HOSTAPD_LOG);
            FILE *f = fopen(HOSTAPD_LOG, "r");
            if (f) {
                char line[512];
                unsigned shown = 0;
                while (fgets(line, sizeof(line), f) && shown < 12) {
                    emit("hp: %s", line);
                    ++shown;
                }
                fclose(f);
            }
            return -EIO;
        }
        FILE *f = fopen(HOSTAPD_LOG, "r");
        if (!f) continue;
        char line[512];
        while (fgets(line, sizeof(line), f))
            if (strstr(line, "AP-ENABLED")) {
                fclose(f);
                return 0;
            }
        fclose(f);
    }
    emit("LDN_ROOM_ERROR HOSTAPD timeout — ultime righe di %s:", HOSTAPD_LOG);
    FILE *f = fopen(HOSTAPD_LOG, "r");
    if (f) {
        char line[512];
        unsigned shown = 0;
        while (fgets(line, sizeof(line), f) && shown < 12) {
            emit("hp: %s", line);
            ++shown;
        }
        fclose(f);
    }
    return -ETIMEDOUT;
}

/* ---------------- sockets ---------------- */

static int open_udp(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(PIA_PORT);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *) &address, sizeof(address)) < 0) {
        close(fd);
        return -1;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    return fd;
}

/* ldndroid: minimal DHCP for test devices (a phone needs DHCP to join; a Switch does
 * not — its IP comes from the LDN auth response and the advertisement). */
static int open_dhcp(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(67);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *) &address, sizeof(address)) < 0) {
        close(fd);
        return -1;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    return fd;
}

static int open_packet(void)
{
    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (fd < 0) return -1;
    int ifindex = (int) if_nametoindex("wlan0");
    if (!ifindex) {
        close(fd);
        return -1;
    }
    struct sockaddr_ll bindTo;
    memset(&bindTo, 0, sizeof(bindTo));
    bindTo.sll_family = AF_PACKET;
    bindTo.sll_protocol = htons(ETH_P_ALL);
    bindTo.sll_ifindex = ifindex;
    if (bind(fd, (struct sockaddr *) &bindTo, sizeof(bindTo)) < 0) {
        close(fd);
        return -1;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    return fd;
}

static int send_eth(const uint8_t dst[6], uint16_t ethertype, const uint8_t *body, size_t len)
{
    if (room.pktFd < 0) return -1;
    uint8_t frame[14 + 1024];
    if (14 + len > sizeof(frame)) return -1;
    memcpy(frame, dst, 6);
    memcpy(frame + 6, room.apMac, 6);
    frame[12] = (uint8_t)(ethertype >> 8);
    frame[13] = (uint8_t)ethertype;
    memcpy(frame + 14, body, len);
    struct sockaddr_ll to;
    memset(&to, 0, sizeof(to));
    to.sll_family = AF_PACKET;
    to.sll_protocol = htons(ethertype);
    to.sll_ifindex = (int) if_nametoindex("wlan0");
    to.sll_halen = 6;
    memcpy(to.sll_addr, dst, 6);
    ssize_t sent = sendto(room.pktFd, frame, 14 + len, 0, (struct sockaddr *) &to, sizeof(to));
    return sent == (ssize_t)(14 + len) ? 0 : -1;
}

/* Teach the station where the room host is (same as GB-Link's probe_arp). */
static void probe_arp(const RoomMember *m)
{
    unsigned a, b, c, d;
    if (sscanf(room.ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return;
    uint8_t ourIp[4] = {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d};
    if (sscanf(m->ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return;
    uint8_t theirIp[4] = {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d};
    uint8_t arp[28] = {0};
    arp[1] = 1;               /* request */
    arp[2] = 0x08; arp[3] = 0x00;
    arp[4] = 6; arp[5] = 4;
    arp[7] = 1;
    memcpy(arp + 8, room.apMac, 6);
    memcpy(arp + 14, ourIp, 4);
    memcpy(arp + 24, theirIp, 4);
    send_eth(m->mac, 0x0806, arp, sizeof(arp));
}

/* ---------------- membership ---------------- */

static int find_station(const uint8_t mac[6])
{
    for (int i = 0; i < room.memberCount; ++i)
        if (!memcmp(room.members[i].mac, mac, 6)) return i;
    return -1;
}

static void remove_member(int slot)
{
    RoomMember m = room.members[slot];
    for (int i = slot; i < room.memberCount - 1; ++i) room.members[i] = room.members[i + 1];
    --room.memberCount;
    if (m.authenticated) {
        run_cmd("ip neigh del %s dev wlan0 2>/dev/null", m.ip);
        reencode();
        emit("LDN_ROOM member left name=%s ip=%s", m.name, m.ip);
    }
}

static void on_associated(const uint8_t mac[6])
{
    int slot = find_station(mac);
    if (slot >= 0) {
        room.members[slot].assocMs = nowMs();
        return;
    }
    int index = -1;
    for (int i = 0; i < room.maximum; ++i) {
        int taken = 0;
        for (int j = 0; j < room.memberCount; ++j) taken |= room.members[j].index == i;
        if (!taken) { index = i; break; }
    }
    if (index < 0 || room.memberCount >= LDN_MAX_MEMBERS) {
        emit("LDN_ROOM_ERROR ROOM_FULL");
        return;
    }
    RoomMember *m = &room.members[room.memberCount++];
    memset(m, 0, sizeof(*m));
    memcpy(m->mac, mac, 6);
    m->index = (uint8_t)index;
    /* the host always takes 169.254.X.1: participants start at .2 */
    snprintf(m->ip, sizeof(m->ip), "169.254.%u.%u", (unsigned)(room.subnet & 255),
             (unsigned)((index + 2) & 255));
    m->assocMs = nowMs();
    /* static neighbour so our datagrams flow without ARP negotiation */
    run_cmd("ip neigh replace %s lladdr %02x:%02x:%02x:%02x:%02x:%02x dev wlan0 nud permanent",
            m->ip, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

/* ---------------- minimal DHCP (test devices) ----------------
 * A phone wants DHCP before it will stay on the network; a Switch does not (its IP
 * comes from the LDN auth response and the advertisement). Enough for the Fase-2
 * join of any laptop/phone against the room. */

static void dhcp_handle(const uint8_t *in, size_t len)
{
    static const uint8_t cookie[4] = {99, 130, 83, 99};
    if (len < 240 || in[0] != 1 || in[1] != 1 || in[2] != 6 || memcmp(in + 236, cookie, 4))
        return;
    int type = 0;
    const uint8_t *opt = in + 240, *end = in + len;
    char hostName[32] = "";
    while (opt + 2 <= end && opt[0] != 255) {
        if (opt[0] == 0) {
            ++opt;
            continue;
        }
        size_t olen = opt[1];
        if (opt + 2 + olen > end) break;
        if (opt[0] == 53 && olen >= 1) type = opt[2];
        else if (opt[0] == 12 && olen < sizeof(hostName)) {
            memcpy(hostName, opt + 2, olen);
            hostName[olen] = 0;
        }
        opt += 2 + olen;
    }
    if (type != 1 && type != 3) return; /* DISCOVER or REQUEST */
    int slot = find_station(in + 28);
    if (slot < 0) {
        on_associated(in + 28); /* DHCP without a seen association (should not happen) */
        slot = find_station(in + 28);
    }
    if (slot < 0) return;
    RoomMember *m = &room.members[slot];
    uint8_t ourIp[4], offered[4];
    unsigned a, b, c, d;
    if (sscanf(room.ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return;
    ourIp[0] = (uint8_t)a; ourIp[1] = (uint8_t)b; ourIp[2] = (uint8_t)c; ourIp[3] = (uint8_t)d;
    if (sscanf(m->ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return;
    offered[0] = (uint8_t)a; offered[1] = (uint8_t)b; offered[2] = (uint8_t)c;
    offered[3] = (uint8_t)d;

    uint8_t reply[300];
    memset(reply, 0, 240);
    reply[0] = 2; reply[1] = 1; reply[2] = 6;
    memcpy(reply + 4, in + 4, 4); /* xid */
    memcpy(reply + 12, in + 28, 6); /* client hardware address */
    memcpy(reply + 16, offered, 4); /* yiaddr: the member's LDN address */
    memcpy(reply + 20, ourIp, 4); /* siaddr */
    memcpy(reply + 28, in + 28, 16); /* chaddr */
    memcpy(reply + 236, cookie, 4);
    size_t n = 240;
    reply[n++] = 53; reply[n++] = 1; reply[n++] = (uint8_t)(type == 1 ? 2 : 5);
    reply[n++] = 54; reply[n++] = 4; memcpy(reply + n, ourIp, 4); n += 4;
    reply[n++] = 51; reply[n++] = 4;
    reply[n++] = 0; reply[n++] = 1; reply[n++] = 0x51; reply[n++] = 0x80; /* 86400 s */
    reply[n++] = 1; reply[n++] = 4;
    reply[n++] = 255; reply[n++] = 255; reply[n++] = 255; reply[n++] = 0;
    reply[n++] = 3; reply[n++] = 4; memcpy(reply + n, ourIp, 4); n += 4;
    reply[n] = 255;

    struct sockaddr_in dest;
    memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    dest.sin_port = htons(68);
    dest.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    struct in_pktinfo info;
    memset(&info, 0, sizeof(info));
    info.ipi_ifindex = room.ifIndex;
    memcpy(&info.ipi_spec_dst, ourIp, 4);
    info.ipi_addr.s_addr = htonl(INADDR_BROADCAST);
    unsigned char control[CMSG_SPACE(sizeof(info))];
    memset(control, 0, sizeof(control));
    struct iovec io = {reply, n};
    struct msghdr message;
    memset(&message, 0, sizeof(message));
    message.msg_name = &dest;
    message.msg_namelen = sizeof(dest);
    message.msg_iov = &io;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    struct cmsghdr *cmsg = CMSG_FIRSTHDR(&message);
    cmsg->cmsg_level = IPPROTO_IP;
    cmsg->cmsg_type = IP_PKTINFO;
    cmsg->cmsg_len = CMSG_LEN(sizeof(info));
    memcpy(CMSG_DATA(cmsg), &info, sizeof(info));

    /* broadcast first; some devices (broadcast flag clear) only take unicast to yiaddr,
     * and a shadowed route can block broadcast: fall back to the client's address */
    int sent = sendmsg(room.dhcpFd, &message, 0);
    if (sent < 0) {
        dest.sin_addr.s_addr = htonl(INADDR_ANY);
        memcpy(&dest.sin_addr, offered, 4);
        message.msg_controllen = 0;
        message.msg_control = NULL;
        sent = sendmsg(room.dhcpFd, &message, 0);
    }
    if (sent < 0) emit("LDN_ROOM_ERROR DHCP_SEND %s", strerror(errno));
    if (type == 3) {
        /* committed: keep the member past the association timeout (it is a plain
         * Wi-Fi device, not an LDN participant: no auth frame, so not advertised) */
        m->leased = 1;
        m->assocMs = nowMs();
        probe_arp(m);
        emit("LDN_ROOM dhcp ack ip=%s mac=%02x%02x%02x%02x%02x%02x%s%s", m->ip, in[28], in[29],
             in[30], in[31], in[32], in[33], hostName[0] ? " host=" : "", hostName);
    }
}

static void handle_auth_frame(const uint8_t *src, const uint8_t *body, size_t len)
{
    /* association and auth arrive back-to-back; register the station on its first
     * auth frame (a station that never authenticates is dropped by the timeout) */
    if (find_station(src) < 0) on_associated(src);
    int slot = find_station(src);
    if (slot < 0) return;
    ldn_host_request_t req;
    static uint8_t work[1536];
    if (!ldn_host_parse_request(&room.net, body, len, &req, work, sizeof(work))) {
        /* A console we cannot parse yet is the interesting case: show the head of the
         * frame (first 3 per station, never any key material) so the mismatch is visible */
        if (room.debugDumps < 3) {
            char hex[3 * 24 + 1];
            unsigned n = len < 24 ? (unsigned) len : 24;
            for (unsigned i = 0; i < n; ++i) snprintf(hex + 3 * i, 4, "%02x ", body[i]);
            hex[3 * n] = 0;
            emit("LDN_ROOM auth unparsed len=%u head=%s", (unsigned) len, hex);
            ++room.debugDumps;
        }
        return;
    }
    emit("LDN_ROOM auth request name=%s app=%u platform=%u", req.name,
         (unsigned) req.app_version, (unsigned) req.platform);
    static uint8_t response[1024];
    int len2 = ldn_host_build_response(&room.net, &req, room.device, 0, response, sizeof(response),
                                       work, sizeof(work));
    if (len2 < 0) return;
    send_eth(src, 0x88b7, response, (size_t)len2);
    emit("LDN_ROOM auth response sent to %02x:%02x:%02x:%02x:%02x:%02x len=%d", src[0], src[1],
         src[2], src[3], src[4], src[5], len2);
    RoomMember *m = &room.members[slot];
    if (!m->authenticated) {
        m->authenticated = 1;
        m->platform = req.platform;
        snprintf(m->name, sizeof(m->name), "%s", req.name);
        probe_arp(m);
        reencode();
        emit("LDN_ROOM member joined index=%d ip=%s name=%s", m->index, m->ip, m->name);
    }
}

/* ---------------- the room loop ---------------- */

static void send_advertisement(void)
{
    if (!room.advLen) return;
    uint8_t frame[24 + sizeof(room.adv)];
    frame[0] = 0xd0;                     /* management, action */
    frame[1] = 0x00;
    frame[2] = frame[3] = 0;
    memcpy(frame + 4, kBroadcast, 6);
    copy_source_mac(room.apMac, frame + 10);
    /* addr3: the room's BSSID (correct 802.11) or broadcast (what GB-Link's ESP32 sends).
     * Kept selectable because "the console ignores it" is invisible from our side. */
    memcpy(frame + 16, room.addr3Broadcast ? kBroadcast : room.apMac, 6);
    memcpy(frame + 24, room.adv, room.advLen);
    /* the AP's own channel: drivers want it spelled out for management TX */
    unsigned freq = 2407 + 5 * (unsigned) room.channel;
    /* CMD_FRAME on this chip accepts the frame and never puts it on the air (measured with the
     * sniffer: 0 advertisements while 137 beacons were captured). The monitor interface does
     * transmit, so it is a selectable path. */
    /* the vendor path takes the payload only: the driver prepends the 802.11 header and uses
     * the interface MAC as addr2, so the header built above is bypassed there */
    int error = room.advTxVendor ? wifi_vendor_send_action("wlan0", room.adv, room.advLen,
                                                           room.channel, room.apMac)
              : room.advTxMonitor ? wifi_monitor_tx(frame, 24 + room.advLen)
                                  : wifi_send_frame(frame, 24 + room.advLen, freq);
    if (error < 0) {
        if (!room.advFail++) /* first failure only: the loop repeats 10x a second */
            emit("LDN_ROOM_ERROR ADV_SEND %d (%s) — il driver rifiuta l'advertisement "
                 "(le varianti provate sono stampate come LDN_FRAME variant …)",
                 error, strerror(error < 0 ? -error : error));
    } else {
        if (!room.advOk && !room.advTxMonitor) { /* first frame on the air: which path worked */
            if (room.advTxVendor) emit("LDN_ROOM adv path=vendor (SENDACTIONFRAME, dwell 100 ms)");
            else emit("LDN_ROOM adv path=%s", wifi_send_frame_path_name());
        }
        ++room.advOk;
    }
}

/* any L2 frame from a non-host MAC means a station is on the air: immediate feedback
 * (a phone shows up as soon as it sends its first DHCP/ARP frame) */
static void copy_source_mac(const uint8_t fallback[6], uint8_t out[6])
{
    /* addr2 must be the address of the interface that carries CMD_FRAME: cfg80211 and the driver
     * both validate it, and a P2P device has its own MAC. Read once, then cached. */
    const char *iface = wifi_tx_iface();
    if (!iface || !strcmp(iface, "wlan0")) {
        memcpy(out, fallback, 6);
        return;
    }
    static char cachedFor[32];
    static uint8_t cached[6];
    if (strcmp(cachedFor, iface)) {
        if (wifi_iface_mac(iface, cached) != 0) {
            memcpy(out, fallback, 6);
            return;
        }
        snprintf(cachedFor, sizeof(cachedFor), "%s", iface);
    }
    memcpy(out, cached, 6);
}

static void note_station(const uint8_t src[6])
{
    int slot = find_station(src);
    if (slot >= 0) {
        room.members[slot].assocMs = nowMs();
        return;
    }
    on_associated(src);
    emit("LDN_ROOM sta seen %02x:%02x:%02x:%02x:%02x:%02x", src[0], src[1], src[2], src[3],
         src[4], src[5]);
}

/* hostapd's own log is the only place an association shows up before any data frame:
 * a console that found the room associates first, then sends the auth frame. Watching it
 * separates "the console never saw us" from "it joined but our auth did not answer". */
static void poll_hostapd_log(void)
{
    FILE *f = fopen(HOSTAPD_LOG, "r");
    if (!f) return;
    if (fseek(f, room.hostapdLogPos, SEEK_SET) != 0) {
        fclose(f);
        return;
    }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        const char *connected = strstr(line, "AP-STA-CONNECTED");
        const char *disconnected = strstr(line, "AP-STA-DISCONNECTED");
        unsigned a, b, c, d, e, g;
        if (connected &&
            sscanf(connected + strlen("AP-STA-CONNECTED"), " %x:%x:%x:%x:%x:%x", &a, &b, &c, &d, &e,
                   &g) == 6) {
            uint8_t mac[6] = {(uint8_t) a, (uint8_t) b, (uint8_t) c, (uint8_t) d, (uint8_t) e,
                              (uint8_t) g};
            int known = find_station(mac) >= 0;
            if (find_station(mac) < 0) on_associated(mac);
            if (!known)
                emit("LDN_ROOM sta associated %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1],
                     mac[2], mac[3], mac[4], mac[5]);
        } else if (disconnected &&
                   sscanf(disconnected + strlen("AP-STA-DISCONNECTED"), " %x:%x:%x:%x:%x:%x", &a,
                          &b, &c, &d, &e, &g) == 6) {
            emit("LDN_ROOM sta disconnected %02x:%02x:%02x:%02x:%02x:%02x", a, b, c, d, e, g);
        }
    }
    room.hostapdLogPos = ftell(f);
    fclose(f);
}

static void *room_loop(void *arg)
{
    (void) arg;
    long lastAdv = nowMs();
    while (room.running) {
    struct pollfd fds[3] = {{room.pktFd, POLLIN, 0}, {room.udpFd, POLLIN, 0},
                            {room.dhcpFd, POLLIN, 0}};
    int n = poll(fds, room.dhcpFd >= 0 ? 3 : 2, 50);
        long now = nowMs();
        if (n > 0) {
            if (fds[0].revents & POLLIN) {
                uint8_t frame[1600];
                ssize_t got = read(room.pktFd, frame, sizeof(frame));
                if (got >= 14 && !(frame[6] & 1) && memcmp(frame + 6, room.apMac, 6) &&
                    (!memcmp(frame, room.apMac, 6) || !memcmp(frame, kBroadcast, 6)))
                    note_station(frame + 6);
                if (got >= 16 && frame[12] == 0x88 && frame[13] == 0xb7 &&
                    (!memcmp(frame, room.apMac, 6) || !memcmp(frame, kBroadcast, 6)))
                    handle_auth_frame(frame + 6, frame + 14, (size_t)got - 14);
            }
            if (fds[1].revents & POLLIN) {
                uint8_t data[2048];
                struct sockaddr_in source;
                socklen_t size = sizeof(source);
                ssize_t got = recvfrom(room.udpFd, data, sizeof(data), 0,
                                       (struct sockaddr *) &source, &size);
                if (got > 0 && ntohs(source.sin_port) == PIA_PORT) {
                    uint32_t addr = ntohl(source.sin_addr.s_addr);
                    if ((addr >> 8 & 0xff) == (uint32_t) room.subnet && (addr >> 24) == 169 &&
                        (addr >> 16 & 0xff) == 254) {
                        uint8_t ip[4] = {(uint8_t)(addr >> 24), (uint8_t)(addr >> 16),
                                         (uint8_t)(addr >> 8), (uint8_t)addr};
                        if (room.onUdpIn) room.onUdpIn(ip, data, (size_t)got);
                    }
                }
            }
            if (fds[2].revents & POLLIN) {
                uint8_t data[1024];
                struct sockaddr_in source;
                socklen_t size = sizeof(source);
                ssize_t got = recvfrom(room.dhcpFd, data, sizeof(data), 0,
                                       (struct sockaddr *) &source, &size);
                if (got > 0) dhcp_handle(data, (size_t) got);
            }
        }
        /* stations that never authenticated leave after the timeout */
        for (int i = 0; i < room.memberCount;) {
            if (!room.members[i].authenticated && !room.members[i].leased &&
                now - room.members[i].assocMs > ASSOC_TIMEOUT_MS)
                remove_member(i);
            else ++i;
        }
        if (now - lastAdv >= ADVERT_MS) {
            lastAdv = now;
            send_advertisement();
        }
        if (now - room.lastHpPollMs >= 1000) {
            room.lastHpPollMs = now;
            poll_hostapd_log();
        }
        if (now - room.lastStatusMs >= 15000) {
            room.lastStatusMs = now;
            int stations = 0;
            for (int i = 0; i < room.memberCount; ++i)
                if (room.members[i].leased || room.members[i].authenticated) ++stations;
            emit("LDN_ROOM status ch=%d hidden=%d sta=%d/%d adv=%u/%u", room.channel,
                 !room.visible, stations, room.memberCount, room.advOk, room.advFail);
        }
    }
    return NULL;
}

/* ---------------- start / stop ---------------- */

int ldn_room_start(const ldn_room_config_t *cfg)
{
    if (room.running) return -EALREADY;
    if (!cfg || cfg->channel < 1 || cfg->channel > 13) return -EINVAL;
    if (!ldn_keys_supports(3)) {
        /* no prod.keys yet: random test keys — the room works for phone-side tests
         * (association, advertisement on the air) but a real Switch would reject it */
        uint8_t random16[16];
        if (rand_bytes(random16, 16)) return -EIO;
        ldn_keys_store("aes_kek_generation_source", random16);
        if (rand_bytes(random16, 16)) return -EIO;
        ldn_keys_store("aes_key_generation_source", random16);
        if (rand_bytes(random16, 16)) return -EIO;
        ldn_keys_store("master_key_12", random16);
        emit("LDN_ROOM keys=random (test mode: senza prod.keys la Switch rifiuta la stanza)");
    } else {
        int kek, gen, m00, m12;
        ldn_keys_status(&kek, &gen, &m00, &m12);
        /* a real Switch needs the genuine values, everything else stays random */
        emit("LDN_ROOM keys=prod.keys (kek=%d gen=%d master00=%d master12=%d)", kek, gen, m00,
             m12);
    }
    memset(&room, 0, sizeof(room));
    room.udpFd = room.pktFd = room.dhcpFd = -1;
    room.onEvent = NULL;
    room.visible = cfg->visible;
    room.lastStatusMs = 0;
    room.channel = cfg->channel;
    room.appVersion = cfg->app_version ? cfg->app_version : LDN_FRLG_APP_VERSION;
    room.maximum = cfg->maximum ? cfg->maximum : LDN_FRLG_MAX_MEMBERS;
    room.advType = cfg->adv_type ? cfg->adv_type : 3;
    room.addr3Broadcast = cfg->addr3_broadcast;
    room.ldnVersion = cfg->ldn_version;
    room.advTxMonitor = cfg->adv_tx_monitor;
    room.advTxVendor = cfg->adv_tx_vendor;
    if (room.maximum > LDN_MAX_MEMBERS) room.maximum = LDN_MAX_MEMBERS;
    snprintf(room.hostName, sizeof(room.hostName), "%s",
             cfg->host_name ? cfg->host_name : "LDNDROID");
    if (cfg->app_data_len > 0 && cfg->app_data_len <= LDN_MAX_APP_DATA) {
        memcpy(room.appData, cfg->app_data, (size_t)cfg->app_data_len);
        room.appDataLen = cfg->app_data_len;
    }

    /* room identity, fixed for its life */
    rand_bytes(room.ssid, 16);
    rand_bytes(room.random, 16);
    rand_bytes(room.device, 8);
    room.challenge = ((uint64_t) rand16() << 48) | ((uint64_t) rand16() << 32) |
                     ((uint64_t) rand16() << 16) | rand16();
    room.advNonce = rand16();
    wb64(room.id, cfg->communication_id);
    room.id[10] = (uint8_t)(cfg->scene_id >> 8);
    room.id[11] = (uint8_t)cfg->scene_id;
    memcpy(room.id + 16, room.ssid, 16);
    room.subnet = 1 + (rand16() % 254);
    snprintf(room.ip, sizeof(room.ip), "169.254.%u.1", (unsigned) room.subnet);

    ldn_network_t derive;
    memset(&derive, 0, sizeof(derive));
    derive.protocol = 3;
    memcpy(derive.random, room.random, 16);
    if (!ldn_keys_network(&derive, room.ccmpKey)) {
        emit("LDN_ROOM_ERROR KEY_DERIVE");
        return -EACCES;
    }

    if (!macText("/sys/class/net/wlan0/address", room.apMac)) {
        emit("LDN_ROOM_ERROR NO_IFACE");
        return -ENODEV;
    }

    /* from here on this interface hosts the room: a scan must never retype it */
    wifi_protect_interface("wlan0");
    /* radio: framework off, no monitor residue, our AP up */
    run_cmd("svc wifi disable");
    usleep(400 * 1000);
    kill_stale_hostapd();
    run_cmd("iw dev p2p0 set type managed 2>/dev/null; ip link set p2p0 down 2>/dev/null");
    run_cmd("ip link set wlan0 down; ip link set wlan0 up");
    int error = write_hostapd_config();
    if (error) return error;
    error = launch_hostapd();
    if (error) {
        emit("LDN_ROOM_ERROR HOSTAPD %s", strerror(-error));
        run_cmd("svc wifi enable");
        return error;
    }
    {
        char ssidHex[33];
        hex16(room.ssid, ssidHex);
        emit("LDN_ROOM ap enabled ssid=%s ch=%d ip=%s (APERTA, %s)", ssidHex, room.channel,
             room.ip, room.visible ? "SSID visibile" : "SSID nascosto: aggiungerla a mano");
    }
    run_cmd("ip addr add %s/24 dev wlan0 2>/dev/null", room.ip);

    room.udpFd = open_udp();
    room.pktFd = open_packet();
    room.ifIndex = (int) if_nametoindex("wlan0");
    if (room.udpFd < 0 || room.pktFd < 0) {
        emit("LDN_ROOM_ERROR SOCKETS");
        if (room.hostapdPid) kill(room.hostapdPid, SIGTERM);
        run_cmd("svc wifi enable");
        return -EIO;
    }
    room.dhcpFd = open_dhcp(); /* optional: without it, test devices need a static IP */
    if (room.dhcpFd < 0) emit("LDN_ROOM_ERROR NO_DHCP (usare IP statico sui dispositivi test)");

    rebuild_net();
    reencode();
    room.running = 1;
    if (pthread_create(&room.thread, NULL, room_loop, NULL) != 0) {
        room.running = 0;
        kill(room.hostapdPid, SIGTERM);
        run_cmd("svc wifi enable");
        return -EIO;
    }
    emit("LDN_ROOM started adv=%zu bytes app_data=%d", room.advLen, room.appDataLen);
    return 0;
}

size_t ldn_room_adv_frame(uint8_t *out, size_t cap)
{
    if (!room.running || !out || !room.advLen || 24 + room.advLen > cap) return 0;
    memset(out, 0, 24);
    out[0] = 0xd0;
    memset(out + 4, 0xff, 6);
    memcpy(out + 10, room.apMac, 6);
    memcpy(out + 16, room.addr3Broadcast ? kBroadcast : room.apMac, 6);
    memcpy(out + 24, room.adv, room.advLen);
    return 24 + room.advLen;
}

static unsigned read_tx_packets(void)
{
    FILE *f = fopen("/sys/class/net/wlan0/statistics/tx_packets", "r");
    unsigned value = 0;
    if (!f) return 0;
    if (fscanf(f, "%u", &value) != 1) value = 0;
    fclose(f);
    return value;
}

int ldn_room_adv_probe(int count, unsigned *delta)
{
    if (!room.running || !room.advLen) return -ENODEV;
    if (count < 1) count = 1;
    if (count > 1000) count = 1000;
    unsigned freq = 2407 + 5 * (unsigned) room.channel;
    /* flush a short settling window so the beacons already in flight do not pollute the count */
    usleep(20 * 1000);
    unsigned before = read_tx_packets();
    int accepted = 0, lastError = 0;
    for (int i = 0; i < count; ++i) {
        uint8_t frame[24 + sizeof(room.adv)];
        memset(frame, 0, 24);
        frame[0] = 0xd0;
        memset(frame + 4, 0xff, 6);
        memcpy(frame + 10, room.apMac, 6);
        memcpy(frame + 16, room.addr3Broadcast ? kBroadcast : room.apMac, 6);
        memcpy(frame + 24, room.adv, room.advLen);
        int error = room.advTxVendor ? wifi_vendor_send_action("wlan0", room.adv, room.advLen,
                                                               room.channel, room.apMac)
                  : room.advTxMonitor ? wifi_monitor_tx(frame, 24 + room.advLen)
                                      : wifi_send_frame(frame, 24 + room.advLen, freq);
        if (error < 0) lastError = error;
        else ++accepted;
    }
    usleep(20 * 1000);
    unsigned after = read_tx_packets();
    if (delta) *delta = after >= before ? after - before : 0;
    if (accepted < count) return lastError ? lastError : -EIO;
    return 0;
}

void ldn_room_stop(void)
{
    if (!room.running) return;
    room.running = 0;
    pthread_join(room.thread, NULL);
    if (room.hostapdPid > 0) {
        kill(room.hostapdPid, SIGTERM);
        waitpid(room.hostapdPid, NULL, 0);
        room.hostapdPid = -1;
    }
    if (room.udpFd >= 0) close(room.udpFd);
    if (room.pktFd >= 0) close(room.pktFd);
    if (room.dhcpFd >= 0) close(room.dhcpFd);
    room.udpFd = room.pktFd = room.dhcpFd = -1;
    run_cmd("svc wifi enable");
    emit("LDN_ROOM stopped");
}

int ldn_room_running(void) { return room.running; }

const char *ldn_room_ip(void) { return room.ip; }

void ldn_room_ssid(uint8_t out[16])
{
    if (out) memcpy(out, room.ssid, 16);
}

void ldn_room_set_event(void (*fn)(const char *)) { room.onEvent = fn; }

void ldn_room_set_udp_in(void (*fn)(const uint8_t ip[4], const uint8_t *data, size_t len))
{
    room.onUdpIn = fn;
}

int ldn_room_udp_out(const char *ipText, const uint8_t *data, size_t len)
{
    if (!room.running || room.udpFd < 0 || len > 1472) return -1;
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(PIA_PORT);
    if (!inet_aton(ipText, &to.sin_addr)) return -1;
    uint32_t addr = ntohl(to.sin_addr.s_addr);
    if ((addr >> 24) != 169 || (addr >> 16 & 0xff) != 254 ||
        (addr >> 8 & 0xff) != (uint32_t) room.subnet)
        return -1;
    return sendto(room.udpFd, data, len, 0, (struct sockaddr *) &to, sizeof(to)) == (ssize_t)len
               ? 0
               : -1;
}

int ldn_room_load_keys_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return -errno;
    char line[512];
    int error = 0, found = 0;
    while (fgets(line, sizeof(line), f)) {
        char *end = strpbrk(line, "\r\n");
        if (end) *end = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        /* prod.keys style: "aes_kek_generation_source = 0123…"; our own: "kek=0123…" */
        char *name = line, *value = eq + 1;
        while (*name == ' ' || *name == '\t') ++name;
        for (char *q = name; *q; ++q)
            if (*q == ' ' || *q == '\t') { *q = 0; break; }
        while (*value == ' ' || *value == '\t') ++value;
        char *tail = value;
        while (*tail) ++tail;
        while (tail > value && (tail[-1] == ' ' || tail[-1] == '\t')) *--tail = 0;
        if (strlen(value) != 32) continue;
        uint8_t bytes[16];
        int ok = 1;
        for (int i = 0; i < 16; ++i) {
            int hi = -1, lo = -1;
            for (int d = 0; d < 16; ++d) {
                const char *digits = "0123456789abcdef";
                if (value[2 * i] == digits[d] || value[2 * i] == (char)(digits[d] - 32)) hi = d;
                if (value[2 * i + 1] == digits[d] || value[2 * i + 1] == (char)(digits[d] - 32))
                    lo = d;
            }
            if (hi < 0 || lo < 0) { ok = 0; break; }
            bytes[i] = (uint8_t)(hi << 4 | lo);
        }
        if (!ok) continue;
        const char *key = NULL;
        if (!strcmp(name, "kek") || !strcmp(name, "aes_kek_generation_source")) key = "aes_kek_generation_source";
        else if (!strcmp(name, "gen") || !strcmp(name, "aes_key_generation_source"))
            key = "aes_key_generation_source";
        else if (!strcmp(name, "master00") || !strcmp(name, "master_key_00")) key = "master_key_00";
        else if (!strcmp(name, "master12") || !strcmp(name, "master_key_12")) key = "master_key_12";
        if (!key) continue;
        if (ldn_keys_store(key, bytes) != 0) error = -EINVAL; /* 0 = stored */
        else ++found;
    }
    fclose(f);
    /* prod.keys carries hundreds of keys: report how many of ours were in there */
    if (found) fprintf(stderr, "ldndroid: %d chiavi LDN caricate da %s\n", found, path);
    return error;
}
