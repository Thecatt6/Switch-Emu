/* ldndroid: radio scan engine (M2). MPL-2.0 original code. */
#include "wifi.h"

#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/* The LDN room SSID the Switch's local wireless host puts in its beacons. */
static const char kRoomSsid[] = "Nintendo";

static unsigned attr_type(const struct nlattr *a) { return (unsigned) (a->nla_type & NLA_TYPE_MASK); }

static const struct nlattr *attr_inner(const struct nlattr *a, int *rem)
{
    *rem = (int) (a->nla_len - NLA_HDRLEN);
    return (const struct nlattr *) ((const char *) a + NLA_HDRLEN);
}

static const struct nlattr *attr_next(const struct nlattr *a, int *rem)
{
    *rem -= NLA_ALIGN(a->nla_len);
    return (const struct nlattr *) ((const char *) a + NLA_ALIGN(a->nla_len));
}

static int attr_ok(const struct nlattr *a, int rem)
{
    return rem >= (int) sizeof(*a) && a->nla_len >= sizeof(*a) && a->nla_len <= rem;
}

static const void *attr_payload(const struct nlattr *a) { return (const char *) a + NLA_HDRLEN; }

static int nl_open(void)
{
    int fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    if (fd < 0) return -errno;
    struct timeval tv = {4, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    return fd;
}

static int nl_resolve(int fd)
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        struct nlattr attr;
        char name[8];
    } request;
    memset(&request, 0, sizeof(request));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh) + NLA_ALIGN(sizeof(request.attr) + 8));
    request.nh.nlmsg_type = GENL_ID_CTRL;
    request.nh.nlmsg_flags = NLM_F_REQUEST;
    request.gh.cmd = CTRL_CMD_GETFAMILY;
    request.gh.version = 2;
    request.attr.nla_type = CTRL_ATTR_FAMILY_NAME;
    request.attr.nla_len = NLA_HDRLEN + 8;
    memcpy((char *) &request.attr + NLA_HDRLEN, "nl80211", 8);
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[4096];
    ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
    if (got < 0) return -errno;
    struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
    if (!NLMSG_OK(nh, (unsigned) got)) return -EIO;
    if (nh->nlmsg_type == NLMSG_ERROR) {
        const struct nlmsgerr *err = NLMSG_DATA(nh);
        return err->error ? -err->error : -ENOENT;
    }
    int rem;
    for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh + NLMSG_HDRLEN +
                                                           NLMSG_ALIGN(sizeof(struct genlmsghdr)));
         attr_ok(a, (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr)));
         a = attr_next(a, &rem)) {
        if (attr_type(a) == CTRL_ATTR_FAMILY_ID) {
            unsigned short id;
            memcpy(&id, attr_payload(a), sizeof(id));
            return id;
        }
    }
    return -ENOENT;
}

static int wlan_ifindex(void)
{
    FILE *file = fopen("/sys/class/net/wlan0/ifindex", "r");
    if (!file) return 0;
    int index = 0;
    if (fscanf(file, "%d", &index) != 1) index = 0;
    fclose(file);
    return index;
}

static int nl_command(int fd, int family, int cmd, uint8_t *extra, size_t extraLength)
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        uint8_t attrs[512];
    } request;
    memset(&request, 0, sizeof(request));
    if (extraLength > sizeof(request.attrs)) return -EINVAL;
    if (extraLength) memcpy(request.attrs, extra, extraLength);
    request.nh.nlmsg_len = (unsigned) (NLMSG_LENGTH(sizeof(request.gh) + extraLength));
    request.nh.nlmsg_type = family;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    request.gh.cmd = cmd;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[4096];
    ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
    if (got < 0) return -errno;
    struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
    if (!NLMSG_OK(nh, (unsigned) got)) return -EIO;
    if (nh->nlmsg_type == NLMSG_ERROR) {
        const struct nlmsgerr *err = NLMSG_DATA(nh);
        return err->error ? -err->error : 0;
    }
    return 0;
}

static void put_attr_u32(uint8_t *out, size_t *offset, int type, uint32_t value)
{
    struct nlattr header = {(unsigned short) (NLA_HDRLEN + 4), (unsigned short) type};
    memcpy(out + *offset, &header, sizeof(header));
    memcpy(out + *offset + NLA_HDRLEN, &value, 4);
    *offset += NLA_ALIGN(header.nla_len);
}

/* A scan trigger: ifindex + one empty SSID (broadcast probe) — the shape `iw dev wlan0 scan`
 * uses. Without SCAN_FREQS the kernel scans every channel of every band. */
static int nl_trigger_scan(int fd, int family)
{
    int ifindex = wlan_ifindex();
    if (!ifindex) return -ENODEV;
    uint8_t attrs[64];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    struct nlattr ssidsHeader = {(unsigned short) NLA_HDRLEN,
                                 (unsigned short) (NL80211_ATTR_SCAN_SSIDS | NLA_F_NESTED)};
    memcpy(attrs + offset, &ssidsHeader, sizeof(ssidsHeader));
    size_t ssidsAt = offset;
    offset += NLA_HDRLEN;
    struct nlattr emptySsid = {(unsigned short) NLA_HDRLEN, 0}; /* empty SSID = broadcast probe */
    memcpy(attrs + offset, &emptySsid, sizeof(emptySsid));
    offset += NLA_HDRLEN;
    ssidsHeader.nla_len = (unsigned short) (offset - ssidsAt);
    memcpy(attrs + ssidsAt, &ssidsHeader, sizeof(ssidsHeader));
    return nl_command(fd, family, NL80211_CMD_TRIGGER_SCAN, attrs, offset);
}

static int sRooms, sNetworks;
static struct WifiRoom *sOut;
static int sMax;

static void add_room(const uint8_t *bssid, unsigned freq, const char *ssid, const uint8_t *ies,
                     size_t iesLength)
{
    if (sRooms >= sMax) return;
    struct WifiRoom *room = &sOut[sRooms];
    memset(room, 0, sizeof(*room));
    memcpy(room->bssid, bssid, 6);
    room->channel = (int) ((freq - 2412) / 5 + 1);
    snprintf(room->ssid, sizeof(room->ssid), "%s", ssid);
    static const char hex[] = "0123456789abcdef";
    size_t kept = iesLength < sizeof(room->iesHex) / 2 ? iesLength : sizeof(room->iesHex) / 2;
    for (size_t i = 0; i < kept; ++i) {
        room->iesHex[2 * i] = hex[ies[i] >> 4];
        room->iesHex[2 * i + 1] = hex[ies[i] & 15];
    }
    room->iesHex[2 * kept] = 0;
    ++sRooms;
}

static void parse_bss(const struct nlmsghdr *nh)
{
    int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
    for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh + NLMSG_HDRLEN +
                                                           NLMSG_ALIGN(sizeof(struct genlmsghdr)));
         attr_ok(a, length); a = attr_next(a, &length)) {
        if (attr_type(a) != NL80211_ATTR_BSS) continue;
        unsigned freq = 0;
        const uint8_t *bssid = NULL, *ies = NULL;
        size_t iesLength = 0;
        int bssRem;
        for (const struct nlattr *b = attr_inner(a, &bssRem); attr_ok(b, bssRem);
             b = attr_next(b, &bssRem)) {
            switch (attr_type(b)) {
            case NL80211_BSS_FREQUENCY:
                if (b->nla_len >= NLA_HDRLEN + 4) memcpy(&freq, attr_payload(b), 4);
                break;
            case NL80211_BSS_BSSID:
                if (b->nla_len >= NLA_HDRLEN + 6) bssid = attr_payload(b);
                break;
            case NL80211_BSS_INFORMATION_ELEMENTS:
                ies = attr_payload(b);
                iesLength = (size_t) (b->nla_len - NLA_HDRLEN);
                break;
            default:
                break;
            }
        }
        if (!freq || !ies || iesLength < 2) continue;
        ++sNetworks;
        char ssid[33] = "";
        int ssidLength = 0;
        if (ies[0] == 0 && ies[1] <= 32 && ies[1] > 0) {
            ssidLength = ies[1] < 32 ? ies[1] : 32;
            memcpy(ssid, ies + 2, ssidLength);
            ssid[ssidLength] = 0;
        }
        if (strcmp(ssid, kRoomSsid)) continue;
        /* The IEs after the SSID carry the room's LDN advertisement (vendor IEs). */
        const uint8_t *tail = ies + 2 + ies[1];
        size_t tailLength = iesLength - 2 - (iesLength > 1 ? ies[1] : 0);
        if (!bssid) continue;
        add_room(bssid, freq, ssid, tail, tailLength);
        printf("LDN beacon: %02x%02x%02x%02x%02x%02x ch=%u ssid=%s tail=%zu B\n",
               bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5],
               (freq - 2412) / 5 + 1, ssid, tailLength);
    }
}

static int nl_dump_scan_results(int fd, int family)
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        char attrs[64];
    } request;
    memset(&request, 0, sizeof(request));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh));
    request.nh.nlmsg_type = family;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.gh.cmd = NL80211_CMD_GET_SCAN;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[131072];
    for (;;) {
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got < 0) return -errno;
        struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
        for (; NLMSG_OK(nh, (unsigned) got); nh = NLMSG_NEXT(nh, got)) {
            if (nh->nlmsg_type == NLMSG_DONE) return 0;
            if (nh->nlmsg_type == NLMSG_ERROR) {
                const struct nlmsgerr *err = NLMSG_DATA(nh);
                return err->error ? -err->error : 0;
            }
            parse_bss(nh);
        }
        if ((nh->nlmsg_flags & NLM_F_MULTI) == 0) return 0;
    }
}

int wifi_scan_rooms(struct WifiRoom *out, int max)
{
    sOut = out;
    sMax = max;
    sRooms = 0;
    sNetworks = 0;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    int error = nl_trigger_scan(fd, family);
    if (error) {
        printf("wifi: TRIGGER_SCAN errore %s\n", strerror(-error));
        close(fd);
        return error;
    }
    for (int attempt = 0; attempt < 12 && !sNetworks; ++attempt) {
        usleep(500 * 1000);
        error = nl_dump_scan_results(fd, family);
        if (error) {
            printf("wifi: GET_SCAN errore %s (tentativo %d)\n", strerror(-error), attempt + 1);
        }
    }
    close(fd);
    printf("wifi: scan completa, %d reti viste, %d stanze LDN\n", sNetworks, sRooms);
    return sRooms;
}

int wifi_last_scan_networks(void) { return sNetworks; }
