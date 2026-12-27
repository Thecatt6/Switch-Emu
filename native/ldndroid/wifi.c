/* ldndroid: radio scan engine (M2). MPL-2.0 original code. */
#include "wifi.h"
#include "ldn_keys.h"

static int iface_flags(const char *name, short set, short clear);
static int nl_set_interface_type(int fd, int family, int ifindex, unsigned type);
static int nl_get_interface_type(int fd, int family, int ifindex, int *type);

#include <arpa/inet.h>
#include <errno.h>
#include <stdlib.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <net/if.h>
#include <stddef.h>
#include <sys/ioctl.h>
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

/* Connect results are not unicast: cfg80211 sends NL80211_CMD_CONNECT with
 * genlmsg_multicast_netns(..., NL80211_MCGRP_MLME), so a socket that did not join the "mlme"
 * group sees the ACK of the request and never the verdict. The group id is not a constant: it is
 * looked up in the family description of "nl80211" through the generic netlink controller. */
#define NL_CTRL_ID 0x10
#define NL_CTRL_CMD_GETFAMILY 3
#define NL_CTRL_ATTR_FAMILY_NAME 2
#define NL_CTRL_ATTR_MCAST_GROUPS 7
#define NL_MCAST_GRP_NAME 1
#define NL_MCAST_GRP_ID 2

static int nl_join_group(int fd, const char *wanted)
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        struct nlattr name;
        char text[8];
    } request;
    memset(&request, 0, sizeof(request));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh));
    request.nh.nlmsg_type = NL_CTRL_ID;
    request.nh.nlmsg_flags = NLM_F_REQUEST;
    request.nh.nlmsg_seq = 1;
    request.gh.cmd = NL_CTRL_CMD_GETFAMILY;
    request.gh.version = 1;
    request.name.nla_type = NL_CTRL_ATTR_FAMILY_NAME;
    request.name.nla_len = NLA_HDRLEN + 8;
    memcpy(request.text, "nl80211", 8);
    request.nh.nlmsg_len += NLA_ALIGN(request.name.nla_len);
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;

    static char buffer[8192];
    ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
    if (got <= 0) return -errno;
    int remaining = (int) got;
    for (struct nlmsghdr *nh = (struct nlmsghdr *) buffer; NLMSG_OK(nh, (unsigned) remaining);
         nh = NLMSG_NEXT(nh, remaining)) {
        if (nh->nlmsg_type == NLMSG_ERROR || (int) nh->nlmsg_type < 16) continue;
        int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
        for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh + NLMSG_HDRLEN +
                NLMSG_ALIGN(sizeof(struct genlmsghdr)));
             attr_ok(a, length); a = attr_next(a, &length)) {
            if (attr_type(a) != NL_CTRL_ATTR_MCAST_GROUPS) continue;
            int groupsRem;
            for (const struct nlattr *g = attr_inner(a, &groupsRem); attr_ok(g, groupsRem);
                 g = attr_next(g, &groupsRem)) {
                int entryRem;
                const char *name = NULL;
                unsigned groupId = 0;
                for (const struct nlattr *e = attr_inner(g, &entryRem); attr_ok(e, entryRem);
                     e = attr_next(e, &entryRem)) {
                    if (attr_type(e) == NL_MCAST_GRP_NAME) name = attr_payload(e);
                    else if (attr_type(e) == NL_MCAST_GRP_ID && e->nla_len >= NLA_HDRLEN + 4)
                        memcpy(&groupId, attr_payload(e), 4);
                }
                if (!name || !groupId || strcmp(name, wanted)) continue;
                if (setsockopt(fd, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &groupId,
                               sizeof(groupId)) < 0)
                    return -errno;
                return 0;
            }
        }
    }
    return -ENOENT;
}

static int nl_open(void)
{
    int fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    if (fd < 0) return -errno;
    struct timeval tv = {4, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    /* Both best effort. Without "mlme" the connect result is invisible (it is multicast);
     * without "scan" the end of a scan is invisible, so a scan that the system aborted looks
     * exactly like one that found nothing. */
    nl_join_group(fd, "mlme");
    nl_join_group(fd, "scan");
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

static const char *sTxIface = "wlan0"; /* which netdev carries CMD_FRAME (wlan_ifindex) */

void wifi_set_tx_iface(const char *name)
{
    if (name && *name) sTxIface = name;
}

const char *wifi_tx_iface(void) { return sTxIface; }

/* cfg80211 answers ENETDOWN for CMD_FRAME on an interface that is not running, so a P2P device
 * (p2p0 ships down on this phone) has to be raised before anything can be sent from it. */
int wifi_iface_up(const char *name)
{
    if (!name || !*name) return -EINVAL;
    int error = iface_flags(name, IFF_UP, 0);
    if (error) return error;
    return 0;
}

static const char *kNlTypes[] = {
    "unknown", "adhoc", "station", "ap", "ap-vlan", "wds", "monitor", "mesh", "p2p-client",
    "p2p-go", "p2p-device", "ocb", "nan",
};

const char *wifi_iface_type_name(int type)
{
    if (type < 0 || type >= (int) (sizeof(kNlTypes) / sizeof(kNlTypes[0]))) return "unknown";
    return kNlTypes[type];
}

int wifi_iface_type(const char *name, int *type)
{
    if (!name || !type) return -EINVAL;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    int ifindex = (int) if_nametoindex(name);
    int error = ifindex ? nl_get_interface_type(fd, family, ifindex, type) : -ENODEV;
    close(fd);
    return error;
}

/* Force a netdev back to a usable type: the type can only be changed while the interface is
 * down, and a p2p0 stuck in monitor mode answers ENETDOWN to every management frame. */
int wifi_iface_type_from_name(const char *typeName)
{
    if (!typeName) return -1;
    for (int i = 1; i < (int) (sizeof(kNlTypes) / sizeof(kNlTypes[0])); ++i)
        if (!strcmp(kNlTypes[i], typeName)) return i;
    return -1;
}

int wifi_set_iface_type_name(const char *name, const char *typeName)
{
    if (!name || !typeName) return -EINVAL;
    int type = -1;
    for (int i = 1; i < (int) (sizeof(kNlTypes) / sizeof(kNlTypes[0])); ++i)
        if (!strcmp(kNlTypes[i], typeName)) type = i;
    if (type < 0) return -EINVAL;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    int ifindex = (int) if_nametoindex(name);
    if (!ifindex) {
        close(fd);
        return -ENODEV;
    }
    iface_flags(name, 0, IFF_UP);
    int error = nl_set_interface_type(fd, family, ifindex, type);
    close(fd);
    if (error) return error;
    return iface_flags(name, IFF_UP, 0);
}

int wifi_iface_mac(const char *name, uint8_t mac[6])
{
    char path[96], text[32] = "";
    snprintf(path, sizeof(path), "/sys/class/net/%s/address", name);
    FILE *file = fopen(path, "r");
    if (!file) return -errno;
    int ok = fgets(text, sizeof(text), file) != NULL;
    fclose(file);
    unsigned values[6];
    if (!ok || sscanf(text, "%x:%x:%x:%x:%x:%x", &values[0], &values[1], &values[2], &values[3],
                      &values[4], &values[5]) != 6)
        return -EINVAL;
    for (int i = 0; i < 6; ++i) mac[i] = (uint8_t) values[i];
    return 0;
}

static int wlan_ifindex(void)
{
    char path[96];
    snprintf(path, sizeof(path), "/sys/class/net/%s/ifindex", sTxIface);
    FILE *file = fopen(path, "r");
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
        uint8_t attrs[1500];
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
    /* the ACK may follow other messages (multicast events) — look for NLMSG_ERROR */
    for (int attempt = 0; attempt < 4; ++attempt) {
        static char buffer[4096];
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got < 0) return -errno;
        struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
        if (!NLMSG_OK(nh, (unsigned) got)) return -EIO;
        if (nh->nlmsg_type == NLMSG_ERROR) {
            const struct nlmsgerr *err = NLMSG_DATA(nh);
            int code = err->error;
            if (!code) return 0;
            return code < 0 ? code : -code; /* already negative from the kernel; keep it so */
        }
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

/* NLA_FLAG: header only, no payload (a 4-byte payload is rejected by nla_validate). */
static void put_attr_flag(uint8_t *out, size_t *offset, int type)
{
    struct nlattr header = {(unsigned short) NLA_HDRLEN, (unsigned short) type};
    memcpy(out + *offset, &header, sizeof(header));
    *offset += NLA_ALIGN(header.nla_len);
}

static void put_attr_buf(uint8_t *out, size_t *offset, int type, const void *data, size_t len)
{
    struct nlattr header = {(unsigned short) (NLA_HDRLEN + len), (unsigned short) type};
    memcpy(out + *offset, &header, sizeof(header));
    memcpy(out + *offset + NLA_HDRLEN, data, len);
    *offset += NLA_ALIGN(header.nla_len);
}

/* CMD_FRAME: transmit a raw management frame (the room's advertisement).
 *
 * mac80211's ieee80211_mgmt_tx_need_offchan() refuses an action frame on an AP
 * interface unless it carries PUBLIC/SELF_PROTECTED/SPECTRUM_MGMT — ours is
 * VENDOR_SPECIFIC (127) — and, when the BSS is not active yet, it returns -EINVAL
 * unless a channel is given. Fullmac drivers (this phone's scsc_wlbt) have their own
 * requirements on top. So: try a small ladder of attribute sets and remember the one
 * the driver accepted, instead of failing the same way for the room's whole life. */
/* How to get a broadcast vendor-specific action frame out of this driver's AP interface:
 * attribute sets tried in order, best guess first. FRAME_NO_STA only exists on very new
 * kernels (368); if the kernel does not know it, that variant is rejected with -EINVAL and
 * the next one is tried. */
typedef struct {
    unsigned freq : 1;
    unsigned noAck : 1;
    unsigned offchan : 1;
    unsigned noSta : 1;
    const char *name;
} frame_variant;

#define NL80211_ATTR_FRAME_NO_STA_VALUE 368

static const frame_variant kVariants[] = {
    {1, 1, 0, 0, "freq+dontwaitack"},
    {1, 1, 1, 0, "freq+dontwaitack+offchan"},
    {1, 0, 1, 0, "freq+offchan"},
    {1, 0, 0, 0, "freq"},
    {0, 1, 0, 0, "dontwaitack"},
    {1, 1, 0, 1, "freq+dontwaitack+nosta"},
    {0, 1, 0, 1, "dontwaitack+nosta"},
    {0, 0, 0, 0, "plain"},
};
#define VARIANT_COUNT ((int) (sizeof(kVariants) / sizeof(kVariants[0])))

static int chosenVariant = -1;
static int reportedVariant = -1;

int wifi_send_frame_path(void) { return chosenVariant; }

const char *wifi_send_frame_path_name(void)
{
    return chosenVariant >= 0 ? kVariants[chosenVariant].name : "unresolved";
}

static int send_frame_variant(int fd, int family, int ifindex, const uint8_t *frame, size_t len,
                              unsigned freq, const frame_variant *variant)
{
    uint8_t attrs[1400];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    if (variant->freq && freq) put_attr_u32(attrs, &offset, NL80211_ATTR_WIPHY_FREQ, freq);
    if (variant->noAck) put_attr_flag(attrs, &offset, NL80211_ATTR_DONT_WAIT_FOR_ACK);
    if (variant->offchan) put_attr_flag(attrs, &offset, NL80211_ATTR_OFFCHANNEL_TX_OK);
    if (variant->noSta) put_attr_flag(attrs, &offset, NL80211_ATTR_FRAME_NO_STA_VALUE);
    put_attr_buf(attrs, &offset, NL80211_ATTR_FRAME, frame, len);
    return nl_command(fd, family, NL80211_CMD_FRAME, attrs, offset);
}

/* The vendor command payloads, byte for byte as the driver defines them in
 * wlan_hdd_ioctl.c. `bssid` is ASCII and NUL-terminated, which is exactly how the driver tells
 * version 2 (< 32-bit int channel, big binary payload) from version 1. */
struct android_wifi_af_params {
    unsigned char bssid[18];
    int channel;
    int dwell_time;
    int len;
    unsigned char data[1040];
};

struct hdd_priv_data {
    uint8_t *buf;
    int used_len;
    int total_len;
};

struct vendor_action_cmd {
    char prefix[16]; /* "SENDACTIONFRAME " including the trailing space */
    struct android_wifi_af_params params;
};

/* The driver computes len_wo_payload as sizeof(*params) - 1040 and reads `len` from it, and it
 * tells v1 from v2 by testing command[33] (the NUL right after the ASCII BSSID). Both must hold
 * or the command is parsed with the wrong layout: fail at build time instead. */
_Static_assert(sizeof(struct android_wifi_af_params) == 1072, "af_params layout changed");
_Static_assert(offsetof(struct android_wifi_af_params, channel) == 20, "channel offset changed");
_Static_assert(offsetof(struct android_wifi_af_params, len) == 28, "len offset changed");
_Static_assert(offsetof(struct vendor_action_cmd, params) == 16, "prefix must be 16 bytes");
_Static_assert(sizeof(struct hdd_priv_data) == 16, "hdd_priv_data layout changed");

int wifi_vendor_send_action(const char *iface, const uint8_t *body, size_t len, int channel,
                            const uint8_t bssid[6])
{
    if (!body || !len || len > sizeof(((struct android_wifi_af_params *) 0)->data))
        return -EINVAL;
    if (!bssid) return -EINVAL;
    struct vendor_action_cmd cmd;
    memset(&cmd, 0, sizeof(cmd));
    memcpy(cmd.prefix, "SENDACTIONFRAME ", 16);
    snprintf((char *) cmd.params.bssid, sizeof(cmd.params.bssid), "%02x:%02x:%02x:%02x:%02x:%02x",
             bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
    cmd.params.channel = channel;
    cmd.params.dwell_time = 100; /* ms; the driver passes it straight to the firmware */
    cmd.params.len = (int) len;
    memcpy(cmd.params.data, body, len);

    struct hdd_priv_data priv;
    memset(&priv, 0, sizeof(priv));
    priv.buf = (uint8_t *) &cmd;
    priv.used_len = 0;
    priv.total_len = (int) sizeof(cmd);

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -errno;
    struct ifreq request;
    memset(&request, 0, sizeof(request));
    strncpy(request.ifr_name, iface, IFNAMSIZ - 1);
    request.ifr_data = (void *) &priv;
    /* SIOCDEVPRIVATE + 1 is the Android "DRIVER" command ioctl: hdd_driver_ioctl -> the table
     * lookup on the command string. NB: the driver reports success even when the frame is then
     * dropped downstream, so only the sniffer can confirm transmission. */
    int error = ioctl(fd, SIOCDEVPRIVATE + 1, &request);
    if (error < 0) error = -errno;
    close(fd);
    return error;
}

/* Raw access to qcacld's Android "DRIVER" command table, for diagnostics: send any command string
 * ("GETBAND", "SENDACTIONFRAME ...", ...) and report what the driver answers. It exists so that a
 * failure can be attributed to the transport (ioctl refused) instead of to the command itself. */
int wifi_drv_command_ex(const char *iface, const char *command, size_t length, char *reply,
                        size_t replySize, int *usedLen, int cmdNumber);

int wifi_drv_command(const char *iface, const char *command, size_t length, char *reply,
                     size_t replySize, int *usedLen)
{
    return wifi_drv_command_ex(iface, command, length, reply, replySize, usedLen,
                               SIOCDEVPRIVATE + 1);
}

int wifi_drv_command_ex(const char *iface, const char *command, size_t length, char *reply,
                        size_t replySize, int *usedLen, int cmdNumber)
{
    if (!iface || !command || !length) return -EINVAL;
    size_t size = length > 4096 ? 4096 : length;
    uint8_t *buffer = calloc(1, size + 1);
    if (!buffer) return -ENOMEM;
    memcpy(buffer, command, size);
    struct hdd_priv_data priv;
    memset(&priv, 0, sizeof(priv));
    priv.buf = buffer;
    priv.used_len = (int) size;
    priv.total_len = (int) size;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        free(buffer);
        return -errno;
    }
    struct ifreq request;
    memset(&request, 0, sizeof(request));
    strncpy(request.ifr_name, iface, IFNAMSIZ - 1);
    request.ifr_data = (void *) &priv;
    int error = ioctl(fd, cmdNumber, &request);
    if (error < 0) error = -errno;
    close(fd);
    if (usedLen) *usedLen = priv.used_len;
    if (reply && replySize) {
        size_t copy = priv.used_len > 0 && (size_t) priv.used_len < size ? (size_t) priv.used_len : size;
        if (copy >= replySize) copy = replySize - 1;
        memcpy(reply, buffer, copy);
        reply[copy] = 0;
    }
    free(buffer);
    return error;
}

int wifi_send_frame(const uint8_t *frame, size_t len, unsigned freq)
{
    if (len > 1200) return -EINVAL;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    int ifindex = wlan_ifindex();
    if (!ifindex) {
        close(fd);
        return -ENODEV;
    }
    int error = -EINVAL;
    if (chosenVariant >= 0) {
        error = send_frame_variant(fd, family, ifindex, frame, len, freq,
                                   &kVariants[chosenVariant]);
        if (!error) {
            close(fd);
            return 0;
        }
    }
    for (int i = 0; i < VARIANT_COUNT; ++i) {
        if (i == chosenVariant) continue;
        error = send_frame_variant(fd, family, ifindex, frame, len, freq, &kVariants[i]);
        if (!error) {
            chosenVariant = i;
            close(fd);
            return 0;
        }
        if (reportedVariant < 0) {
            /* one line per variant, once: the operator sees exactly what the driver said */
            printf("LDN_FRAME variant %s -> %d (%s)\n", kVariants[i].name, error,
                   strerror(-error));
            fflush(stdout);
        }
    }
    reportedVariant = 0; /* everything reported once: stop repeating */
    close(fd);
    return error;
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

/* ---------------- M2b: dedicated monitor interface + raw beacon capture ---------------- */

#include <net/if.h>
#include <netpacket/packet.h>
#include <net/ethernet.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <time.h>

static unsigned sMonChannel;

static int phy_index(void)
{
    FILE *file = fopen("/sys/class/ieee80211/phy0/index", "r");
    if (!file) return 0;
    int index = 0;
    if (fscanf(file, "%d", &index) != 1) index = 0;
    fclose(file);
    return index;
}

static int iface_flags(const char *name, short set, short clear)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -errno;
    struct ifreq request;
    memset(&request, 0, sizeof(request));
    snprintf(request.ifr_name, sizeof(request.ifr_name), "%s", name);
    if (ioctl(fd, SIOCGIFFLAGS, &request) < 0) {
        int error = -errno;
        close(fd);
        return error;
    }
    request.ifr_flags |= set;
    request.ifr_flags &= (short) ~clear;
    int result = ioctl(fd, SIOCSIFFLAGS, &request);
    int error = result < 0 ? -errno : 0;
    close(fd);
    return error;
}

static int sysfs_ifindex(const char *name)
{
    char path[96];
    snprintf(path, sizeof(path), "/sys/class/net/%s/ifindex", name);
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    int index = 0;
    if (fscanf(file, "%d", &index) != 1) index = 0;
    fclose(file);
    return index;
}

static int nl_create_monitor(int fd, int family, const char *name)
{
    int phy = phy_index();
    uint8_t attrs[128];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_WIPHY, (uint32_t) phy);
    struct nlattr nameHeader = {(unsigned short) (NLA_HDRLEN + strlen(name) + 1),
                                (unsigned short) NL80211_ATTR_IFNAME};
    memcpy(attrs + offset, &nameHeader, sizeof(nameHeader));
    offset += NLA_HDRLEN;
    strcpy((char *) attrs + offset, name);
    offset += NLA_ALIGN(nameHeader.nla_len);
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_MONITOR);
    return nl_command(fd, family, NL80211_CMD_NEW_INTERFACE, attrs, offset);
}

static void nl_delete_monitor(int fd, int family, int ifindex)
{
    if (!ifindex) return;
    uint8_t attrs[16];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    nl_command(fd, family, NL80211_CMD_DEL_INTERFACE, attrs, offset);
}

static int nl_set_interface_type(int fd, int family, int ifindex, unsigned type)
{
    uint8_t attrs[16];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFTYPE, type);
    return nl_command(fd, family, NL80211_CMD_SET_INTERFACE, attrs, offset);
}

/* NL80211_CMD_GET_INTERFACE: the only way to know whether a netdev is still a P2P device or was
 * left in monitor mode by an earlier capture. */
static int nl_get_interface_type(int fd, int family, int ifindex, int *type)
{
    uint8_t attrs[16];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        uint8_t attrs[64];
    } request;
    memset(&request, 0, sizeof(request));
    memcpy(request.attrs, attrs, offset);
    request.nh.nlmsg_len = (unsigned) (NLMSG_LENGTH(sizeof(request.gh) + offset));
    request.nh.nlmsg_type = family;
    request.nh.nlmsg_flags = NLM_F_REQUEST;
    request.gh.cmd = NL80211_CMD_GET_INTERFACE;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    for (int attempt = 0; attempt < 4; ++attempt) {
        static char buffer[4096];
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got < 0) return -errno;
        struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
        if (!NLMSG_OK(nh, (unsigned) got)) return -EIO;
        if (nh->nlmsg_type == NLMSG_ERROR) {
            const struct nlmsgerr *err = NLMSG_DATA(nh);
            return err->error ? (err->error < 0 ? err->error : -err->error) : -EIO;
        }
        int remaining = (int) (nh->nlmsg_len - NLMSG_LENGTH(sizeof(struct genlmsghdr)));
        uint8_t *cursor = (uint8_t *) NLMSG_DATA(nh) + sizeof(struct genlmsghdr);
        while (remaining >= (int) sizeof(struct nlattr)) {
            const struct nlattr *attribute = (const struct nlattr *) cursor;
            if (attribute->nla_len < sizeof(struct nlattr) || attribute->nla_len > remaining) break;
            if (attribute->nla_type == NL80211_ATTR_IFTYPE && attribute->nla_len >= NLA_HDRLEN + 4) {
                uint32_t value;
                memcpy(&value, cursor + NLA_HDRLEN, 4);
                *type = (int) value;
                return 0;
            }
            int step = (int) NLA_ALIGN(attribute->nla_len);
            cursor += step;
            remaining -= step;
        }
    }
    return -EIO;
}

static int nl_set_channel(int fd, int family, int ifindex, unsigned channel)
{
    uint8_t attrs[64];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    put_attr_u32(attrs, &offset, NL80211_ATTR_WIPHY_FREQ, 2412 + (channel - 1) * 5);
    put_attr_u32(attrs, &offset, NL80211_ATTR_WIPHY_CHANNEL_TYPE, NL80211_CHAN_NO_HT);
    return nl_command(fd, family, NL80211_CMD_SET_CHANNEL, attrs, offset);
}

/* Set the room collectors from a capture context. */
static struct WifiRoom *mOut;
static int mMax, mRooms, mBeaconsAny;

static void note_room(const uint8_t *bssid, unsigned channel, const uint8_t *ies, size_t iesLength)
{
    if (mRooms >= mMax) return;
    struct WifiRoom *room = &mOut[mRooms];
    memset(room, 0, sizeof(*room));
    memcpy(room->bssid, bssid, 6);
    room->channel = (int) channel;
    snprintf(room->ssid, sizeof(room->ssid), "%s", kRoomSsid);
    static const char hex[] = "0123456789abcdef";
    size_t kept = iesLength < sizeof(room->iesHex) / 2 ? iesLength : sizeof(room->iesHex) / 2;
    for (size_t i = 0; i < kept; ++i) {
        room->iesHex[2 * i] = hex[ies[i] >> 4];
        room->iesHex[2 * i + 1] = hex[ies[i] & 15];
    }
    room->iesHex[2 * kept] = 0;
    ++mRooms;
}

/* One captured frame: radiotap + 802.11 management. Beacons (subtype 8) carry the IEs. */
static void capture_frame(const uint8_t *frame, ssize_t length)
{
    if (length < 36) return;
    unsigned radiotapLength = frame[2] | frame[3] << 8;
    if (radiotapLength < 8 || radiotapLength > (unsigned) length) {
        /* some drivers deliver raw 802.11 without a radiotap header */
        radiotapLength = 0;
    } else if (frame[radiotapLength] != 0x80 && frame[radiotapLength] != 0x50) {
        /* radiotap length sane but no beacon/probe-resp there: try without radiotap */
        if (frame[0] == 0x80 || frame[0] == 0x50) radiotapLength = 0;
    }
    const uint8_t *dot11 = frame + radiotapLength;
    if (length - radiotapLength < 36) return;
    unsigned version = dot11[0] & 3, type = (dot11[0] >> 2) & 3, subtype = (dot11[0] >> 4) & 15;
    if (version != 0 || type != 0) return; /* management frames only */
    if (subtype != 8 && subtype != 5) return; /* beacon or probe response */
    const uint8_t *bssid = dot11 + 10; /* addr3 = transmitter for beacons */
    const uint8_t *ies = dot11 + 24 + 12; /* fixed parameters after the 24-byte header */
    ssize_t iesLength = length - radiotapLength - 36;
    if (iesLength < 2) return;
    ++mBeaconsAny;
    char ssid[33] = "";
    size_t ssidEnd = 0;
    int isRoom = 0;
    for (ssize_t offset = 0; offset + 2 <= iesLength; ) {
        unsigned tag = ies[offset], tagLength = ies[offset + 1];
        if (offset + 2 + tagLength > iesLength) break;
        if (tag == 0) {
            size_t n = tagLength < 32 ? tagLength : 32;
            memcpy(ssid, ies + offset + 2, n);
            ssid[n] = 0;
            ssidEnd = (size_t) (offset + 2 + tagLength);
            isRoom = !strcmp(ssid, kRoomSsid);
        }
        offset += 2 + tagLength;
    }
    if (isRoom && ssidEnd) {
        printf("monitor: beacon LDN da %02x%02x%02x%02x%02x%02x \"%s\" IEs %zu B\n",
               bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], ssid,
               (size_t) iesLength - ssidEnd);
        note_room(bssid, sMonChannel, ies + ssidEnd, (size_t) iesLength - ssidEnd);
    }
}

static unsigned sMonChannel;

/* How the monitor interface is obtained. scsc_wlbt refuses NEW_INTERFACE monitor (EOPNOTSUPP
 * on the field device), so the ladder falls back to retyping an existing interface of the same
 * phy — p2p0 first (it is idle, the phone's Wi-Fi stays up), wlan0 as last resort. */
enum { MON_NEW_IFACE, MON_RETYPE_P2P0, MON_RETYPE_WLAN0 };

struct MonitorSetup {
    int kind;
    int ifindex;
    char name[16];
    unsigned originalType; /* what to restore with SET_INTERFACE (0 = delete instead) */
    int wifiDisabled;      /* we ran "svc wifi disable" for the channel control */
    int wlan0Downed;       /* we brought wlan0 down with SIOCSIFFLAGS */
};

static char sProtected[16];

void wifi_protect_interface(const char *name)
{
    snprintf(sProtected, sizeof(sProtected), "%s", name ? name : "");
}

static int monitor_setup(int fd, int family, struct MonitorSetup *setup)
{
    memset(setup, 0, sizeof(*setup));
    int error = nl_create_monitor(fd, family, "monldn0");
    if (!error) {
        setup->kind = MON_NEW_IFACE;
        setup->ifindex = sysfs_ifindex("monldn0");
        snprintf(setup->name, sizeof(setup->name), "monldn0");
        if (!setup->ifindex) return -EIO;
        return 0;
    }
    printf("monitor: interfaccia nuova rifiutata (%s) — provo a cambiare tipo a una esistente\n",
           strerror(-error));
    /* Order matters. The retype is one-way on this driver, so the interface we sacrifice must
     * never be the one that transmits: wifi-aware0 (NAN) and swlan0 are idle, p2p0 is the P2P
     * device we may need to send from, wlan0 hosts the room. */
    static const struct {
        const char *name;
        int kind;
    } retype[] = {
        {"wifi-aware0", MON_RETYPE_P2P0},
        {"swlan0", MON_RETYPE_P2P0},
        {"p2p0", MON_RETYPE_P2P0},
        {"wlan0", MON_RETYPE_WLAN0},
    };
    for (unsigned i = 0; i < sizeof(retype) / sizeof(retype[0]); ++i) {
        if (sProtected[0] && !strcmp(retype[i].name, sProtected)) {
            printf("monitor: %s ospita la stanza, non la converto\n", retype[i].name);
            continue;
        }
        int ifindex = sysfs_ifindex(retype[i].name);
        if (!ifindex) continue;
        int previousType = -1;
        if (nl_get_interface_type(fd, family, ifindex, &previousType)) previousType = -1;
        if (previousType == NL80211_IFTYPE_MONITOR) {
            /* A monitor vdev left over from an earlier run stays bound to nothing and captures
             * no frame at all: reusing it is how a run silently measures zero. Cycle it through
             * station and back, which re-binds it to the phy. */
            printf("monitor: %s è rimasta in monitor da una run precedente — la riciclo\n",
                   retype[i].name);
            iface_flags(retype[i].name, 0, IFF_UP);
            int error2 = nl_set_interface_type(fd, family, ifindex, NL80211_IFTYPE_STATION);
            if (!error2) error2 = nl_set_interface_type(fd, family, ifindex, NL80211_IFTYPE_MONITOR);
            if (error2) {
                printf("monitor: riciclo di %s rifiutato (%s)\n", retype[i].name, strerror(-error2));
                continue;
            }
            setup->kind = retype[i].kind;
            setup->ifindex = ifindex;
            snprintf(setup->name, sizeof(setup->name), "%s", retype[i].name);
            setup->originalType = NL80211_IFTYPE_STATION;
            printf("monitor: %s riciclata in monitor\n", setup->name);
            return 0;
        }
        if (previousType < 0) previousType = NL80211_IFTYPE_STATION;
        /* a type change requires the interface down */
        iface_flags(retype[i].name, 0, IFF_UP);
        if ((error = nl_set_interface_type(fd, family, ifindex, NL80211_IFTYPE_MONITOR))) {
            printf("monitor: %s -> MONITOR rifiutato (%s)\n", retype[i].name, strerror(-error));
            continue;
        }
        setup->kind = retype[i].kind;
        setup->ifindex = ifindex;
        snprintf(setup->name, sizeof(setup->name), "%s", retype[i].name);
        setup->originalType = (unsigned) previousType; /* what to put back in teardown */
        printf("monitor: %s è ora in modalità monitor\n", setup->name);
        return 0;
    }
    return -EOPNOTSUPP;
}

static void monitor_teardown(int fd, int family, struct MonitorSetup *setup)
{
    if (setup->kind == MON_NEW_IFACE) {
        nl_delete_monitor(fd, family, setup->ifindex);
    } else {
        /* NL80211_CMD_SET_INTERFACE needs the interface down: an up one is answered with EINVAL,
         * and a p2p0 left in monitor mode makes every later CMD_FRAME fail with ENETDOWN */
        iface_flags(setup->name, 0, IFF_UP);
        if (setup->originalType == NL80211_IFTYPE_UNSPECIFIED)
            setup->originalType = NL80211_IFTYPE_STATION; /* never restore "nothing" */
        int error = nl_set_interface_type(fd, family, setup->ifindex, setup->originalType);
        int raised = iface_flags(setup->name, IFF_UP, 0);
        printf("monitor: %s riportata al tipo %d (%s)%s\n", setup->name, setup->originalType,
               error ? strerror(-error) : "ok",
               (!error && raised) ? " — non e' ripartita: ./ldndroid iface " : "");
        fflush(stdout);
    }
    if (setup->wlan0Downed) {
        iface_flags("wlan0", IFF_UP, 0);
    }
    /* always end with the framework enabled: it rebuilds every role (and re-creates p2p0 with
     * the right type even if our SET_INTERFACE restore was refused) and reconnects the phone */
    if (setup->wifiDisabled) {
        system("svc wifi enable");
        printf("monitor: Wi-Fi riattivato (la connessione torna in pochi secondi)\n");
        setup->wifiDisabled = 0;
    }
}

/* The channel control needs an idle radio: EBUSY on SET_CHANNEL means another interface of the
 * phy owns the channel. Ladder: leave wlan0 alone; down it; only if still busy, disable the
 * Wi-Fi framework entirely. The capture is ~12 s; everything is restored afterwards. */
/* qcacld (this phone's driver) refuses to tune a monitor interface through nl80211, but exposes
 * a vendor sysfs node for exactly that: writing "<channel> <mac_id>" calls wlan_hdd_set_mon_chan.
 * Reading it back is the only reliable success check. */
static int sysfs_set_monitor_channel(const char *iface, int channel)
{
    char path[96], wanted[24];
    snprintf(path, sizeof(path), "/sys/class/net/%s/monitor_mode_channel", iface);
    if (access(path, W_OK) != 0) return -ENOENT;
    snprintf(wanted, sizeof(wanted), "%d 0", channel);
    FILE *file = fopen(path, "w");
    if (!file) return -errno;
    int ok = fprintf(file, "%s", wanted) > 0;
    int error = fclose(file);
    if (!ok || error) return -EIO;
    printf("monitor: canale %d impostato via sysfs (%s)\n", channel, path);
    return 0;
}

/* Tuning a monitor vdev on this driver fails even with the radio free (EINVAL after EBUSY), and
 * the ladder that tries anyway downs wlan0 and disables the framework: never do that by default.
 * Follow mode needs no tuning at all, because the framework's own scans hop channels and the
 * monitor hears whatever the radio is tuned to at that instant. */
int sAllowChannelLadder;

static int monitor_prepare_channels(int fd, int family, struct MonitorSetup *setup)
{
    int error = sysfs_set_monitor_channel(setup->name, 1);
    if (!error) return 0;
    error = nl_set_channel(fd, family, setup->ifindex, 1);
    if (!error) return 0;
    if (!sAllowChannelLadder) {
        printf("monitor: canale non impostabile (%s): resto in follow mode, cioè ascolto il canale "
               "su cui la radio si trova mentre il framework scansiona\n", strerror(-error));
        return 0;
    }
    printf("monitor: canale rifiutato (%s) — la radio è occupata da wlan0; la stacco per i ~12 s di cattura\n",
           strerror(-error));
    if ((setup->wlan0Downed = iface_flags("wlan0", 0, IFF_UP) == 0) != 0) {
        printf("monitor: wlan0 giù; riprovo il canale…\n");
        error = nl_set_channel(fd, family, setup->ifindex, 1);
        if (!error) return 0;
    }
    printf("monitor: ancora occupato — disattivo il Wi-Fi (svc wifi disable)…\n");
    system("svc wifi disable");
    setup->wifiDisabled = 1;
    for (int second = 0; second < 6; ++second) {
        sleep(1);
        FILE *file = fopen("/sys/class/net/wlan0/operstate", "r");
        if (!file) break; /* the interface is gone: the radio is free */
        char state[32] = "";
        if (fgets(state, sizeof(state), file) && !strncmp(state, "down", 4)) {
            fclose(file);
            break;
        }
        fclose(file);
    }
    /* the interface may have been recreated by the driver with a different ifindex */
    setup->ifindex = sysfs_ifindex(setup->name);
    if (!setup->ifindex) {
        printf("monitor: %s è scomparsa col Wi-Fi spento; riprovo a crearla…\n", setup->name);
        int wasDisabled = setup->wifiDisabled, downed = setup->wlan0Downed;
        int setupError = monitor_setup(fd, family, setup);
        if (setupError) return setupError;
        setup->wifiDisabled = wasDisabled;
        setup->wlan0Downed = downed;
    }
    iface_flags(setup->name, IFF_UP, 0);
    error = nl_set_channel(fd, family, setup->ifindex, 1);
    if (error) {
        printf("monitor: i canali restano inaccessibili anche a radio libera (%s)\n",
               strerror(-error));
    }
    return error;
}

int wifi_monitor_rooms(struct WifiRoom *out, int max, unsigned seconds)
{
    mOut = out;
    mMax = max;
    mRooms = 0;
    mBeaconsAny = 0;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    struct MonitorSetup setup;
    int error = monitor_setup(fd, family, &setup);
    if (error) {
        printf("monitor: nessuna via disponibile su questo driver (%s)\n", strerror(-error));
        close(fd);
        return error;
    }
    if ((error = iface_flags(setup.name, IFF_UP, 0))) {
        printf("monitor: ifup fallito (%s)\n", strerror(-error));
        monitor_teardown(fd, family, &setup);
        close(fd);
        return error;
    }
    /* the channel control needs an idle radio: do it before binding the capture socket, since
     * it may recreate the interface (new ifindex) */
    if ((error = monitor_prepare_channels(fd, family, &setup))) {
        monitor_teardown(fd, family, &setup);
        close(fd);
        return error;
    }

    int packet = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (packet < 0) {
        printf("monitor: socket AF_PACKET fallita (%s)\n", strerror(-errno));
        monitor_teardown(fd, family, &setup);
        close(fd);
        return -errno;
    }
    struct sockaddr_ll address;
    memset(&address, 0, sizeof(address));
    address.sll_family = AF_PACKET;
    address.sll_protocol = htons(ETH_P_ALL);
    address.sll_ifindex = setup.ifindex;
    if (bind(packet, (struct sockaddr *) &address, sizeof(address)) < 0) {
        printf("monitor: bind fallita (%s)\n", strerror(-errno));
        close(packet);
        monitor_teardown(fd, family, &setup);
        close(fd);
        return -errno;
    }
    struct timeval tv = {0, 200 * 1000};
    setsockopt(packet, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    printf("monitor: cattura per %u s sui canali 1-11 via %s\n", seconds, setup.name);
    time_t started = time(NULL);
    static uint8_t buffer[8192];
    for (unsigned channel = 1; channel <= 11 && time(NULL) - started < seconds; ++channel) {
        if ((error = nl_set_channel(fd, family, setup.ifindex, channel))) {
            printf("monitor: canale %u rifiutato (%s)\n", channel, strerror(-error));
            continue;
        }
        sMonChannel = channel;
        unsigned beaconsBefore = mBeaconsAny;
        time_t slice = time(NULL);
        while (time(NULL) - slice < 1 && time(NULL) - started < seconds) {
            ssize_t got = read(packet, buffer, sizeof(buffer));
            if (got > 0) capture_frame(buffer, got);
        }
        printf("monitor: ch%u beacon visti finora %u (+%u)\n", channel, mBeaconsAny,
               mBeaconsAny - beaconsBefore);
        if (mRooms) break; /* found the room: no need to keep hopping */
    }
    close(packet);
    monitor_teardown(fd, family, &setup);
    close(fd);
    printf("monitor: fine cattura, %d beacon totali, %d stanze LDN\n", mBeaconsAny, mRooms);
    return mRooms;
}

/* ---------------- advertisement TX from the monitor interface ---------------- */

struct MonitorSetup;

static struct {
    int fd, ifindex, open;
    char name[16];
    struct MonitorSetup setup;   /* kept so close can restore or delete the interface */
} monTx;

int wifi_monitor_tx_active(void) { return monTx.open; }

int wifi_monitor_tx_open(void)
{
    if (monTx.open) return 0;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    struct MonitorSetup setup;
    int error = monitor_setup(fd, family, &setup);
    if (error) {
        printf("monitor-tx: nessuna interfaccia monitor utilizzabile (%s)\n", strerror(-error));
        close(fd);
        return error;
    }
    if ((error = iface_flags(setup.name, IFF_UP, 0))) {
        printf("monitor-tx: ifup fallito (%s)\n", strerror(-error));
        monitor_teardown(fd, family, &setup);
        close(fd);
        return error;
    }
    /* do NOT touch the channel: the AP is already on it, and retuning is refused by this chip */
    int packet = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (packet < 0) {
        monitor_teardown(fd, family, &setup);
        close(fd);
        return -errno;
    }
    int one = 1;
    setsockopt(packet, SOL_SOCKET, SO_PRIORITY, &one, sizeof(one));
    monTx.fd = packet;
    monTx.ifindex = setup.ifindex;
    monTx.open = 1;
    monTx.setup = setup;      /* the interface must STAY monitor: no teardown here */
    snprintf(monTx.name, sizeof(monTx.name), "%s", setup.name);
    printf("monitor-tx: trasmetto gli advertisement via %s (stesso canale dell'AP)\n",
           monTx.name);
    close(fd);
    return 0;
}

int wifi_monitor_tx(const uint8_t *frame, size_t length)
{
    if (!monTx.open) {
        int error = wifi_monitor_tx_open();
        if (error) return error;
    }
    if (!frame || length < 24) return -EINVAL;
    /* radiotap: version 0, no fields, 8-byte header */
    static uint8_t buffer[8 + 0x600];
    if (8 + length > sizeof(buffer)) return -EMSGSIZE;
    memset(buffer, 0, 8);
    buffer[2] = 8;                                   /* radiotap length */
    memcpy(buffer + 8, frame, length);

    struct sockaddr_ll address;
    memset(&address, 0, sizeof(address));
    address.sll_family = AF_PACKET;
    address.sll_protocol = htons(ETH_P_ALL);
    address.sll_ifindex = monTx.ifindex;
    address.sll_halen = 6;
    memcpy(address.sll_addr, frame + 4, 6);          /* addr1 */
    ssize_t sent = sendto(monTx.fd, buffer, 8 + length, 0, (struct sockaddr *) &address,
                          sizeof(address));
    if (sent < 0) return -errno;
    return 0;
}

void wifi_monitor_tx_close(void)
{
    if (!monTx.open) return;
    close(monTx.fd);
    monTx.fd = 0;
    monTx.open = 0;
    /* give the interface back (type restored or the extra one deleted) */
    int fd = nl_open();
    if (fd >= 0) {
        int family = nl_resolve(fd);
        if (family >= 0) monitor_teardown(fd, family, &monTx.setup);
        close(fd);
    }
    printf("monitor-tx: chiuso\n");
}

/* ---------------- LDN advertisement sniffing (ground truth from a real console) ---------------- */

static const uint8_t kAdvMagic[8] = {0x7f, 0x00, 0x22, 0xaa, 0x04, 0x00, 0x01, 0x01};
static int sAdvSeen, sAdvChannel;
static uint32_t sAdvCrc;
static int sBeacons, sProbes, sManagements;
/* Probe bookkeeping: a hidden AP never shows up in a passive scan, the only way the phone can
 * find the room is a directed probe request answered by the AP. These counters answer exactly
 * that question: did we ask, and did the room answer? */
static int sProbeResps, sProbeRespsRoom, sProbesDirected;
static char sProbeAsked[6][33];
static int sProbeAskedCount;
static char sRoomSsidHex[33];

static void remember_probe_ssid(const char *ssid)
{
    if (!ssid[0]) return;
    for (int i = 0; i < sProbeAskedCount; ++i)
        if (!strcmp(sProbeAsked[i], ssid)) return;
    if (sProbeAskedCount >= 6) return;
    snprintf(sProbeAsked[sProbeAskedCount], sizeof(sProbeAsked[0]), "%s", ssid);
    ++sProbeAskedCount;
}

static void hex_into(char *out, size_t cap, const uint8_t *data, size_t length)
{
    static const char digits[] = "0123456789abcdef";
    size_t used = 0;
    for (size_t i = 0; i < length && used + 3 < cap; ++i) {
        out[used++] = digits[data[i] >> 4];
        out[used++] = digits[data[i] & 15];
    }
    out[used] = 0;
}

static int frequency_to_channel(unsigned freq)
{
    if (freq == 2484) return 14;
    if (freq >= 2412 && freq <= 2472) return (int) (freq - 2407) / 5;
    if (freq >= 4910 && freq <= 5825) return (int) (freq - 5000) / 5;
    return 0;
}

/* The channel a client would have to aim at, read from the radiotap header the driver prefixes:
 * without it "ch=0" was all we could say about a room we intend to join. */
static int radiotap_channel(const uint8_t *frame, ssize_t length)
{
    if (length < 8) return 0;
    unsigned headerLength = frame[2] | frame[3] << 8;
    if (headerLength < 8 || headerLength > (unsigned) length) return 0;
    uint32_t present = frame[4] | frame[5] << 8 | frame[6] << 16 | (uint32_t) frame[7] << 24;
    int offset = 8;
    for (int bit = 0; bit <= 3; ++bit) {
        if (!(present & (1u << bit))) continue;
        if (bit == 0) {                                  /* TSFT: 8 bytes, 8-byte aligned */
            offset = (offset + 7) & ~7;
            offset += 8;
        } else if (bit == 1 || bit == 2) {                /* FLAGS, RATE: 1 byte each */
            offset += 1;
        } else {                                         /* CHANNEL: freq (u16) + flags (u16) */
            offset = (offset + 1) & ~1;
            if (offset + 4 > (int) length) return 0;
            unsigned freq = frame[offset] | frame[offset + 1] << 8;
            return frequency_to_channel(freq);
        }
    }
    return 0;
}

/* A console-hosted LDN room is its own AP: to know whether we can associate without a supplicant
 * we have to read its beacon. Keeps every access point seen (bounded), because the interesting
 * question is whether the room's own AP is on the air at all, with which SSID and security. */
#define MAX_SEEN_APS 32

struct SeenAp {
    uint8_t bssid[6];
    char ssid[65];
    int channel;
    int security;
    unsigned beacons;
    int cipher;   /* first group cipher suite of the RSN IE, 0 when absent */
    int akm;      /* first AKM suite: 2 = PSK, 8 = SAE, 18 = OWE */
    int pmf;      /* RSN capabilities: MFPC/MFPR bits */
};

static struct SeenAp sAps[MAX_SEEN_APS];
static uint8_t sRoomBssid[6]; /* bssid of the last advertisement seen */
static int sRoomBssidSet;
static int radiotap_channel(const uint8_t *frame, ssize_t length);
static int sApCount;
static int sBeaconChannel, sBeaconSeen;

enum { SEC_UNKNOWN, SEC_OPEN, SEC_WPA, SEC_WPA2, SEC_WPA3 };

static void note_beacon(const uint8_t *dot11, ssize_t length)
{
    if (length < 36) return;
    sBeaconSeen = 1;
    sBeaconChannel = sAdvChannel;
    int privacy = (dot11[34] | dot11[35] << 8) & 0x0010; /* capability: privacy bit */
    int rsn = 0, wpa = 0, sae = 0, rsnDetail = 0;
    int cipher = 0, akm = 0, pmf = 0;
    char ssid[65] = "";
    const uint8_t *ies = dot11 + 36;
    ssize_t left = length - 36;
    while (left >= 2) {
        unsigned id = ies[0], size = ies[1];
        if ((ssize_t) (size + 2) > left) break;
        if (id == 0) {
            unsigned n = size > 32 ? 32 : size;
            hex_into(ssid, sizeof(ssid), ies + 2, n);
        } else if (id == 48) {
            rsn = 1;
            /* AKM list: 00:0f:ac:08 = SAE (WPA3), 00:0f:ac:02 = PSK */
            for (unsigned i = 0; i + 4 <= size; ++i)
                if (ies[2 + i] == 0x00 && ies[3 + i] == 0x0f && ies[4 + i] == 0xac &&
                    ies[5 + i] == 0x08)
                    sae = 1;
            rsnDetail = 1;
        } else if (id == 221 && size >= 4 && ies[2] == 0x00 && ies[3] == 0x50 &&
                   ies[4] == 0xf2 && ies[5] == 0x01) {
            wpa = 1;
        }
        ies += size + 2;
        left -= size + 2;
    }
    int security = sae ? SEC_WPA3 : rsn ? SEC_WPA2 : wpa ? SEC_WPA : privacy ? SEC_WPA2 : SEC_OPEN;
    /* RSN IE layout: version(2) group cipher(4) pairwise count(2) + 4n AKM count(2) + 4n
     * capabilities(2). Kept minimal: the last byte of each suite id is enough to name it. */
    if (rsnDetail) {
        const uint8_t *ie = NULL;
        unsigned ieSize = 0;
        const uint8_t *scan = dot11 + 36;
        ssize_t remain = length - 36;
        while (remain >= 2) {
            unsigned id2 = scan[0], size2 = scan[1];
            if ((ssize_t) (size2 + 2) > remain) break;
            if (id2 == 48) {
                ie = scan + 2;
                ieSize = size2;
                break;
            }
            scan += size2 + 2;
            remain -= size2 + 2;
        }
        if (ie && ieSize >= 8) {
            unsigned pairwise = (ie[6] | ie[7] << 8) & 0xff;
            cipher = ie[5];
            unsigned offset = 8 + 4 * pairwise;
            if (ieSize >= offset + 2) {
                unsigned akms = (ie[offset] | ie[offset + 1] << 8) & 0xff;
                if (akms && ieSize >= offset + 6) akm = ie[offset + 5];
            }
        }
    }
    /* one entry per BSSID: beacons repeat ten times a second */
    for (int i = 0; i < sApCount; ++i) {
        if (!memcmp(sAps[i].bssid, dot11 + 16, 6)) {
            ++sAps[i].beacons;
            return;
        }
    }
    if (sApCount >= MAX_SEEN_APS) return;
    struct SeenAp *ap = &sAps[sApCount++];
    memcpy(ap->bssid, dot11 + 16, 6);
    snprintf(ap->ssid, sizeof(ap->ssid), "%s", ssid);
    ap->channel = sAdvChannel;
    ap->security = security;
    ap->beacons = 1;
    ap->cipher = cipher;
    ap->akm = akm;
    ap->pmf = pmf;
}

static const char *security_name(int security)
{
    switch (security) {
        case SEC_OPEN: return "aperta";
        case SEC_WPA: return "WPA";
        case SEC_WPA2: return "WPA2";
        case SEC_WPA3: return "WPA3";
        default: return "sconosciuta";
    }
}

static void sniff_frame(const uint8_t *frame, ssize_t length)
{
    unsigned radiotap = frame[2] | frame[3] << 8;
    if (radiotap < 8 || radiotap > (unsigned) length) radiotap = 0;
    if ((ssize_t) radiotap + 24 > length) return;
    const uint8_t *dot11 = frame + radiotap;
    if ((dot11[0] & 0x0c) != 0) return;                 /* not a management frame */
    int frameChannel = radiotap_channel(frame, length);
    if (frameChannel) sAdvChannel = frameChannel;
    ++sManagements;
    if ((dot11[0] & 0xf0) == 0x80) {                     /* beacon: proves the capture works */
        ++sBeacons;
        note_beacon(dot11, length - (ssize_t) radiotap);
    }
    if ((dot11[0] & 0xf0) == 0x40) {                     /* probe request: someone is asking */
        ++sProbes;
        /* probe requests have no fixed parameters: the IEs start right after the header */
        ssize_t iesLength = length - (ssize_t) radiotap - 24;
        const uint8_t *ies = dot11 + 24;
        for (ssize_t offset = 0; offset + 2 <= iesLength; ) {
            unsigned tag = ies[offset], tagLength = ies[offset + 1];
            if (offset + 2 + tagLength > iesLength) break;
            if (tag == 0 && tagLength) {                 /* directed probe: names a specific SSID */
                char ssid[33] = "";
                size_t n = tagLength < 32 ? tagLength : 32;
                memcpy(ssid, ies + offset + 2, n);
                ssid[n] = 0;
                ++sProbesDirected;
                remember_probe_ssid(ssid);
            }
            offset += 2 + tagLength;
        }
    }
    if ((dot11[0] & 0xf0) == 0x50) {                     /* probe response: the AP answered */
        ++sProbeResps;
        ssize_t iesLength = length - (ssize_t) radiotap - 36;
        const uint8_t *ies = dot11 + 36;                 /* 24 header + 12 fixed */
        char ssid[33] = "";
        for (ssize_t offset = 0; offset + 2 <= iesLength; ) {
            unsigned tag = ies[offset], tagLength = ies[offset + 1];
            if (offset + 2 + tagLength > iesLength) break;
            if (tag == 0) {
                size_t n = tagLength < 32 ? tagLength : 32;
                memcpy(ssid, ies + offset + 2, n);
                ssid[n] = 0;
            }
            offset += 2 + tagLength;
        }
        if (sRoomBssidSet && !memcmp(dot11 + 10, sRoomBssid, 6)) {
            ++sProbeRespsRoom;
            if (sProbeRespsRoom == 1) {
                printf("sniff: LA STANZA HA RISPOSTO a una probe request: bssid=%02x%02x%02x%02x%02x%02x "
                       "ssid=%.32s%s\n",
                       dot11[10], dot11[11], dot11[12], dot11[13], dot11[14], dot11[15], ssid,
                       sRoomSsidHex[0] && !strcmp(ssid, sRoomSsidHex) ? " (uguale a quello annunciato)" : "");
                fflush(stdout);
            }
        }
    }
    if ((dot11[0] & 0xf0) != 0xd0) return;               /* not an action frame */
    const uint8_t *body = dot11 + 24;
    ssize_t bodyLength = length - (ssize_t) radiotap - 24;
    if (bodyLength < 52) return;
    if (memcmp(body, kAdvMagic, 8)) return;

    memcpy(sRoomBssid, dot11 + 16, 6);
    sRoomBssidSet = 1;
    ++sAdvSeen;
    uint32_t crc = 0xffffffffu;
    for (ssize_t i = 0; i < bodyLength; ++i) {
        crc ^= body[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)(-(int32_t)(crc & 1)));
    }
    uint32_t fingerprint = ~crc;
    int repeat = fingerprint == sAdvCrc;
    sAdvCrc = fingerprint;
    if (repeat) return;                                  /* the same advertisement, 10x a second */

    char hex[2 * 480 + 1];
    hex_into(hex, sizeof(hex), body, (size_t) bodyLength < 480 ? (size_t) bodyLength : 480);
    unsigned long long commId = 0;
    for (int i = 0; i < 8; ++i) commId = (commId << 8) | body[12 + i];
    unsigned scene = (unsigned)(body[22] << 8) | body[23];
    char ssid[33];
    hex_into(ssid, sizeof(ssid), body + 28, 16);
    snprintf(sRoomSsidHex, sizeof(sRoomSsidHex), "%s", ssid);
    printf("LDN_ADV ch=%d bssid=%02x%02x%02x%02x%02x%02x len=%zd version=%u enc=%u size=%u\n",
           sAdvChannel, dot11[10], dot11[11], dot11[12], dot11[13], dot11[14], dot11[15],
           bodyLength, body[44], body[45], (unsigned)(body[46] << 8) | body[47]);
    printf("  commid=%016llx scene=%u ssid=%s\n", commId, scene, ssid);
    printf("  body=%s\n", hex);
    fflush(stdout);
}

static void sniff_report(void)
{
    printf("sniff: %d management (%d beacon, %d probe request, %d probe response), "
           "%d advertisement LDN distinti\n",
           sManagements, sBeacons, sProbes, sProbeResps, sAdvSeen);
    if (sProbesDirected) {
        printf("sniff: %d probe request dirette (con SSID):", sProbesDirected);
        for (int i = 0; i < sProbeAskedCount; ++i) printf(" %.32s", sProbeAsked[i]);
        printf("\n");
    }
    if (sRoomBssidSet && !sProbeRespsRoom && sProbesDirected)
        printf("sniff: la stanza NON ha risposto alle probe dirette: il suo AP non si fa trovare "
               "con una scansione, quindi il framework non potra' mai selezionarlo.\n");
    if (!sManagements) {
        /* the driver's monitor vdev occasionally comes up attached to nothing: without a single
         * frame the run proves nothing, so say what to do instead of leaving it ambiguous */
        printf("sniff: nessun frame: in questa esecuzione il monitor non ha visto l'aria.\n"
               "sniff: rimedi, in ordine: 1) cmd wifi status (e' connesso? su che canale?)\n"
               "sniff: 2) rilancia ./ldndroid scan --seconds 10  3) se persiste:\n"
               "sniff:    cmd wifi set-wifi-enabled disabled ; sleep 3 ; "
               "cmd wifi set-wifi-enabled enabled\n");
        return;
    }
    for (int i = 0; i < sApCount; ++i) {
        /* the room's own AP carries the BSSID of the advertisements: mark it, so a client knows
         * exactly which SSID/channel/security to aim at */
        int isRoom = sRoomBssidSet && !memcmp(sAps[i].bssid, sRoomBssid, 6);
        if (isRoom && sAps[i].security != SEC_OPEN)
            printf("sniff:   rsn della stanza: cifratura=0x%02x akm=0x%02x (2=PSK, 8=SAE, 18=OWE)\n",
                   sAps[i].cipher, sAps[i].akm);
        printf("sniff: AP %s%02x%02x%02x%02x%02x%02x ch=%d sicurezza=%s ssid=%s%s\n",
               isRoom ? "DELLA STANZA " : "", sAps[i].bssid[0], sAps[i].bssid[1],
               sAps[i].bssid[2], sAps[i].bssid[3], sAps[i].bssid[4], sAps[i].bssid[5],
               sAps[i].channel, security_name(sAps[i].security),
               sAps[i].ssid[0] ? sAps[i].ssid : "-",
               sAps[i].ssid[0] ? "" : " (ssid nascosto)");
    }
    if (sManagements == 0)
        printf("sniff: nessun frame ricevuto: la cattura non funziona (canale non sintonizzato)\n");
    else if (sAdvSeen == 0)
        printf("sniff: la cattura funziona ma nessun advertisement e' passato: i frame non ci sono\n");
    else
        printf("sniff: gli advertisement sono in onda\n");
}

/* Sniffs our own transmissions from the monitor interface the TX path already holds: same
 * process, same interface, so a single command answers "are our frames on the air?". */
int wifi_sniff_own_adv(unsigned seconds)
{
    if (!monTx.open) return -ENODEV;
    int packet = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (packet < 0) return -errno;
    struct sockaddr_ll address;
    memset(&address, 0, sizeof(address));
    address.sll_family = AF_PACKET;
    address.sll_protocol = htons(ETH_P_ALL);
    address.sll_ifindex = monTx.ifindex;
    if (bind(packet, (struct sockaddr *) &address, sizeof(address)) < 0) {
        close(packet);
        return -errno;
    }
    struct timeval tv = {0, 200 * 1000};
    setsockopt(packet, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    sAdvSeen = sBeacons = sProbes = sManagements = 0;
    sProbeResps = sProbeRespsRoom = sProbesDirected = 0;
    sProbeAskedCount = 0;
    sAdvCrc = 0;
    sBeaconSeen = 0;
    sApCount = 0;
    sAdvChannel = 0;
    static uint8_t buffer[8192];
    time_t started = time(NULL);
    while (time(NULL) - started < (time_t) seconds) {
        ssize_t got = read(packet, buffer, sizeof(buffer));
        if (got > 0) sniff_frame(buffer, got);
    }
    close(packet);
    sniff_report();
    return sAdvSeen;
}

int wifi_sniff_adv(unsigned seconds, int channel)
{
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    struct MonitorSetup setup;
    int borrowed = 0;
    if (channel == 0 && monTx.open) {
        /* the room already put an interface in monitor to transmit: reuse it instead of
         * re-typing anything (which could take wlan0 — the AP — down) */
        memset(&setup, 0, sizeof(setup));
        setup.kind = -1;              /* borrowed: nothing to restore */
        setup.ifindex = monTx.ifindex;
        snprintf(setup.name, sizeof(setup.name), "%s", monTx.name);
        borrowed = 1;
        printf("sniff: riuso l'interfaccia monitor %s del trasmettitore\n", setup.name);
    }
    int error = borrowed ? 0 : monitor_setup(fd, family, &setup);
    if (error) {
        printf("sniff: nessuna via al monitor su questo driver (%s)\n", strerror(-error));
        close(fd);
        return error;
    }
    if ((error = iface_flags(setup.name, IFF_UP, 0))) {
        monitor_teardown(fd, family, &setup);
        close(fd);
        return error;
    }
    /* follow mode must not touch the radio at all: our AP owns the channel and tearing wlan0
     * down would kill the very room we are trying to watch */
    if (!borrowed && channel != 0 && (error = monitor_prepare_channels(fd, family, &setup))) {
        monitor_teardown(fd, family, &setup);
        close(fd);
        return error;
    }
    int packet = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (packet < 0) {
        monitor_teardown(fd, family, &setup);
        close(fd);
        return -errno;
    }
    struct sockaddr_ll address;
    memset(&address, 0, sizeof(address));
    address.sll_family = AF_PACKET;
    address.sll_protocol = htons(ETH_P_ALL);
    address.sll_ifindex = setup.ifindex;
    if (bind(packet, (struct sockaddr *) &address, sizeof(address)) < 0) {
        close(packet);
        monitor_teardown(fd, family, &setup);
        close(fd);
        return -errno;
    }
    struct timeval tv = {0, 200 * 1000};
    setsockopt(packet, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    sAdvSeen = 0;
    sAdvCrc = 0;
    sBeacons = sProbes = sManagements = 0;
    sProbeResps = sProbeRespsRoom = sProbesDirected = 0;
    sProbeAskedCount = 0;
    sBeaconSeen = 0;
    sApCount = 0;
    static uint8_t buffer[8192];
    if (channel == 0) {
        /* follow mode: no channel control at all. Used while our own room is on the air, so
         * the radio is already tuned to that channel and a chip that refuses to retune can
         * still be listened to. */
        sAdvChannel = 0;
        printf("sniff: advertisement LDN sul canale corrente, %u s (nessun cambio canale)\n",
               seconds);
        time_t started = time(NULL);
        while (time(NULL) - started < (time_t) seconds) {
            ssize_t got = read(packet, buffer, sizeof(buffer));
            if (got > 0) sniff_frame(buffer, got);
        }
    } else if (channel > 0) {
        printf("sniff: advertisement LDN, canale %d, %u s\n", channel, seconds);
        error = sysfs_set_monitor_channel(setup.name, channel);
        if (error && (error = nl_set_channel(fd, family, setup.ifindex, channel))) {
            printf("sniff: canale %d rifiutato (%s)\n", channel, strerror(-error));
        } else {
            sAdvChannel = channel;
            time_t started = time(NULL);
            while (time(NULL) - started < (time_t) seconds) {
                ssize_t got = read(packet, buffer, sizeof(buffer));
                if (got > 0) sniff_frame(buffer, got);
            }
        }
    } else {
        static const int channels[] = {1, 6, 11};
        printf("sniff: advertisement LDN sui canali 1/6/11, %u s ciascuno\n", seconds);
        for (size_t i = 0; i < sizeof(channels) / sizeof(channels[0]); ++i) {
            if (sysfs_set_monitor_channel(setup.name, channels[i]) != 0 &&
                (error = nl_set_channel(fd, family, setup.ifindex, channels[i])))
                continue;
            sAdvChannel = channels[i];
            time_t slice = time(NULL);
            while (time(NULL) - slice < (time_t) seconds) {
                ssize_t got = read(packet, buffer, sizeof(buffer));
                if (got > 0) sniff_frame(buffer, got);
            }
        }
    }
    close(packet);
    if (!borrowed) monitor_teardown(fd, family, &setup);
    close(fd);
    sniff_report();
    return sAdvSeen;
}

/* ---------------- M3a: AP through the system's vendor hostapd ---------------- */

#include <fcntl.h>
#include <stdarg.h>
#include <dirent.h>
#include <signal.h>
#include <sys/wait.h>

#define AP_CONF "/data/local/tmp/ldndroid-ap.conf"
#define AP_LOG "/data/local/tmp/ldndroid-ap.log"
#define AP_SSID "TestLDN"
#define HOSTAPD_BIN "/vendor/bin/hw/hostapd"
#define HOSTAPD_LIB "/vendor/lib64:/vendor/lib64/hw"

/* Later milestones replace this hand-written config with the room's: SSID "Nintendo",
 * vendor_elements = the LDN advertisement IEs, wpa_psk = the CCMP key derived from
 * prod.keys (M4). The structure is already what the real config will look like. */
static int write_ap_config(void)
{
    FILE *conf = fopen(AP_CONF, "w");
    if (!conf) return -errno;
    fprintf(conf, "interface=wlan0\n");
    fprintf(conf, "driver=nl80211\n");
    fprintf(conf, "ssid=%s\n", AP_SSID);
    fprintf(conf, "channel=6\n");
    fprintf(conf, "hw_mode=g\n");
    fprintf(conf, "auth_algs=1\n");
    fprintf(conf, "wpa=0\n");
    fclose(conf);
    return 0;
}

static int log_contains(const char *needle)
{
    FILE *log = fopen(AP_LOG, "r");
    if (!log) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), log)) {
        if (strstr(line, needle)) {
            found = 1;
            break;
        }
    }
    fclose(log);
    return found;
}

int wifi_ap_test(unsigned seconds)
{
    int error = write_ap_config();
    if (error) {
        printf("ap: config non scrivibile (%s)\n", strerror(-error));
        return error;
    }
    printf("ap: config scritta in %s\n", AP_CONF);
    system("svc wifi disable");
    sleep(2);
    iface_flags("wlan0", IFF_UP, 0); /* hostapd sets the AP type itself via nl80211 */

    pid_t pid = fork();
    if (pid == 0) {
        int log = open(AP_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (log >= 0) {
            dup2(log, 1);
            dup2(log, 2);
            close(log);
        }
        setenv("LD_LIBRARY_PATH", HOSTAPD_LIB, 1);
        execl(HOSTAPD_BIN, "hostapd", "-dd", AP_CONF, (char *) NULL);
        _exit(127);
    }
    if (pid < 0) {
        printf("ap: fork fallita\n");
        system("svc wifi enable");
        return -errno;
    }
    printf("ap: hostapd avviato (pid %d), attendo AP-ENABLED (max %u s)…\n", (int) pid, seconds);
    int enabled = 0;
    for (unsigned i = 0; i < seconds; ++i) {
        sleep(1);
        if (kill(pid, 0) != 0) break; /* exited early: the log tells why */
        if (log_contains("AP-ENABLED")) {
            enabled = 1;
            break;
        }
    }
    if (enabled) {
        printf("ap: AP-ENABLED — il telefono sta trasmettendo beacon \"%s\" (ch 6)!\n", AP_SSID);
        printf("ap: verificabile ora da un altro dispositivo (cerca la rete %s)\n", AP_SSID);
        sleep(5); /* keep it on briefly so the user can see it */
    } else {
        printf("ap: AP-ENABLED non visto — ultime righe di %s:\n", AP_LOG);
        FILE *log = fopen(AP_LOG, "r");
        if (log) {
            char line[512];
            unsigned shown = 0;
            long length = 0;
            fseek(log, 0, SEEK_END);
            length = ftell(log);
            fseek(log, length > 2048 ? length - 2048 : 0, SEEK_SET);
            while (fgets(line, sizeof(line), log) && shown < 8) {
                printf("  %s", line);
                ++shown;
            }
            fclose(log);
        }
    }
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    system("svc wifi enable");
    printf("ap: Wi-Fi riattivato\n");
    return enabled ? 0 : -EIO;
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

/* ---------------- client role: associate to the room ourselves ----------------
 *
 * Android's network selection only ever looks at scan results, and the room's AP has a null
 * SSID in its beacon and does not answer directed probes, so it can never be selected through
 * the framework. nl80211 does not have that restriction: CMD_CONNECT takes the BSSID (which we
 * took from the advertisement) and the passphrase, and cfg80211 reports success only after the
 * driver completed association *and* the 4-way handshake — which makes it a passphrase test.

 * WLAN cipher/AKM suite identifiers (linux/ieee80211.h); the uapi nl80211.h does not define
 * them and pulling in the kernel header is not an option here. */
#define LDN_CIPHER_CCMP 0x000fac04u
#define LDN_AKM_PSK 0x000fac02u
#define LDN_WPA_VERSION_1 0x1u

/* GET_SCAN dump, looking for one BSSID: the beacon is broadcast, so the entry exists even
 * though its SSID is empty. Returns the frequency, or 0 when the BSS was not seen yet. */
static unsigned assoc_find_freq(int fd, int family, const uint8_t bssid[6])
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
    } request;
    memset(&request, 0, sizeof(request));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh));
    request.nh.nlmsg_type = (unsigned short) family;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.gh.cmd = NL80211_CMD_GET_SCAN;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return 0;

    static char buffer[131072];
    unsigned found = 0;
    for (;;) {
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) break;
        int remaining = (int) got;
        struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
        for (; NLMSG_OK(nh, (unsigned) remaining); nh = NLMSG_NEXT(nh, remaining)) {
            if (nh->nlmsg_type == NLMSG_DONE) return found;
            if (nh->nlmsg_type == NLMSG_ERROR) return found;
            int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
            for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh +
                    NLMSG_HDRLEN + NLMSG_ALIGN(sizeof(struct genlmsghdr)));
                 attr_ok(a, length); a = attr_next(a, &length)) {
                if (attr_type(a) != NL80211_ATTR_BSS) continue;
                unsigned freq = 0;
                const uint8_t *seen = NULL;
                int bssRem;
                for (const struct nlattr *b = attr_inner(a, &bssRem); attr_ok(b, bssRem);
                     b = attr_next(b, &bssRem)) {
                    if (attr_type(b) == NL80211_BSS_FREQUENCY && b->nla_len >= NLA_HDRLEN + 4)
                        memcpy(&freq, attr_payload(b), 4);
                    else if (attr_type(b) == NL80211_BSS_BSSID && b->nla_len >= NLA_HDRLEN + 6)
                        seen = attr_payload(b);
                }
                if (freq && seen && !memcmp(seen, bssid, 6)) found = freq;
            }
        }
        if ((nh->nlmsg_flags & NLM_F_MULTI) == 0) return found;
    }
    return found;
}

/* CMD_CONNECT: the driver does the association and the 4-way; the reply is the verdict. */
static int assoc_connect(int fd, int family, int ifindex, const uint8_t bssid[6], unsigned freq,
                         const char *ssid, const char *passphrase, int waitSeconds)
{
    uint8_t attrs[512];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    put_attr_u32(attrs, &offset, NL80211_ATTR_WIPHY_FREQ, freq);
    put_attr_buf(attrs, &offset, NL80211_ATTR_MAC, bssid, 6);
    put_attr_buf(attrs, &offset, NL80211_ATTR_SSID, ssid, strlen(ssid));
    put_attr_u32(attrs, &offset, NL80211_ATTR_AUTH_TYPE, NL80211_AUTHTYPE_OPEN_SYSTEM);
    put_attr_u32(attrs, &offset, NL80211_ATTR_WPA_VERSIONS, LDN_WPA_VERSION_1);
    put_attr_u32(attrs, &offset, NL80211_ATTR_CIPHER_SUITES_PAIRWISE, LDN_CIPHER_CCMP);
    put_attr_u32(attrs, &offset, NL80211_ATTR_CIPHER_SUITE_GROUP, LDN_CIPHER_CCMP);
    put_attr_u32(attrs, &offset, NL80211_ATTR_AKM_SUITES, LDN_AKM_PSK);
    /* The passphrase would travel in NL80211_ATTR_PMK, but cfg80211 accepts it only from a driver
     * that advertises NL80211_EXT_FEATURE_4WAY_HANDSHAKE_STA_PSK; qcacld does not, and answers
     * -EINVAL. With no passphrase we ask for the association alone and the 4-way stays in
     * userspace, which is what wpa_supplicant does on this kind of driver. */
    if (passphrase && *passphrase)
        put_attr_buf(attrs, &offset, NL80211_ATTR_PMK, passphrase, strlen(passphrase));
    else {
        printf("assoc: nessuna PSK all'offload: chiedo la sola associazione\n");
        /* EAPOL does not go to packet sockets: cfg80211 delivers 0x888e only to the owner of the
         * control port. Registering it makes the frames arrive here as CONTROL_PORT_FRAME events,
         * with SOCKET_OWNER keeping the connection tied to this netlink socket. */
        put_attr_flag(attrs, &offset, NL80211_ATTR_CONTROL_PORT);
        put_attr_buf(attrs, &offset, NL80211_ATTR_CONTROL_PORT_ETHERTYPE, "\x8e\x88", 2);
        put_attr_flag(attrs, &offset, NL80211_ATTR_SOCKET_OWNER);
    }

    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        uint8_t payload[512];
    } request;
    memset(&request, 0, sizeof(request));
    memcpy(request.payload, attrs, offset);
    request.nh.nlmsg_len = (unsigned) NLMSG_LENGTH(sizeof(request.gh) + offset);
    request.nh.nlmsg_type = (unsigned short) family;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    request.gh.cmd = NL80211_CMD_CONNECT;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;

    /* the reply arrives when the connect work finishes: association plus handshake, so allow it
     * several seconds. Events (scan results) may interleave and are skipped. */
    static char buffer[8192];
    for (int waited = 0; waited < waitSeconds; ++waited) {
        struct pollfd pfd = {fd, POLLIN, 0};
        int ready = poll(&pfd, 1, 1000);
        if (ready < 0) return -errno;
        if (!ready) continue;
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) return -errno;
        int remaining = (int) got;
        for (struct nlmsghdr *nh = (struct nlmsghdr *) buffer; NLMSG_OK(nh, (unsigned) remaining);
             nh = NLMSG_NEXT(nh, remaining)) {
            if (nh->nlmsg_type != NLMSG_ERROR) continue;
            const struct nlmsgerr *err = NLMSG_DATA(nh);
            return err->error < 0 ? err->error : 0;
        }
    }
    return -ETIMEDOUT;
}

/* CONTROL_PORT_FRAME events on the netlink socket we used for the connect. An EAPOL-Key 1/4 here
 * means the 4-way can be finished in userspace, which is the only option on this driver. */
static int control_port_watch(int fd, int seconds, int *seen)
{
    *seen = 0;
    for (int waited = 0; waited < seconds; ++waited) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 1000) <= 0) continue;
        static char buffer[8192];
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) continue;
        int remaining = (int) got;
        for (struct nlmsghdr *nh = (struct nlmsghdr *) buffer; NLMSG_OK(nh, (unsigned) remaining);
             nh = NLMSG_NEXT(nh, remaining)) {
            if (nh->nlmsg_type != NLMSG_ERROR && nh->nlmsg_type < 16) continue; /* not genl */
            const struct genlmsghdr *gh = NLMSG_DATA(nh);
            if (gh->cmd != NL80211_CMD_CONTROL_PORT_FRAME) continue;
            int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
            const uint8_t *frame = NULL;
            size_t frameLength = 0;
            for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh +
                    NLMSG_HDRLEN + NLMSG_ALIGN(sizeof(struct genlmsghdr)));
                 attr_ok(a, length); a = attr_next(a, &length)) {
                if (attr_type(a) == NL80211_ATTR_FRAME) {
                    frame = attr_payload(a);
                    frameLength = (size_t) (a->nla_len - NLA_HDRLEN);
                }
            }
            if (!frame) continue;
            ++*seen;
            /* the frame is ethernet-shaped: 6+6+2 header, then EAPOL */
            const uint8_t *eapol = frameLength > 14 ? frame + 14 : frame;
            size_t eapolLength = frameLength > 14 ? frameLength - 14 : frameLength;
            if (eapolLength >= 7 && eapol[1] == 3) {
                unsigned info = (unsigned) (eapol[5] << 8) | eapol[6];
                printf("eapol: EAPOL-Key %s%s%s frame %zu B (key info 0x%04x)\n",
                       (info & 0x0080) ? "1/4 " : (info & 0x0100) ? "3/4 " : "",
                       (info & 0x0008) ? "MIC " : "", (info & 0x2000) ? "SECURE " : "",
                       frameLength, info);
            } else {
                printf("eapol: frame tipo %u, %zu B\n",
                       eapolLength > 1 ? eapol[1] : 0, frameLength);
            }
            fflush(stdout);
        }
    }
    return *seen;
}

int wifi_assoc(const char *ifname, const uint8_t bssid[6], const char *ssid, const char *passphrase,
               int scanSeconds, unsigned freqHint)
{
    if (!ssid || strlen(ssid) < 1 || strlen(ssid) > 32) return -EINVAL;
    if (passphrase && *passphrase && (strlen(passphrase) < 8 || strlen(passphrase) > 63)) return -EINVAL;
    int ifindex = ifname && *ifname ? sysfs_ifindex(ifname) : wlan_ifindex();
    if (!ifindex) return -ENODEV;
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    int type = -1;
    if (!nl_get_interface_type(fd, family, ifindex, &type) && type != NL80211_IFTYPE_STATION) {
        iface_flags(ifname, 0, IFF_UP);
        int error = nl_set_interface_type(fd, family, ifindex, NL80211_IFTYPE_STATION);
        printf("assoc: interfaccia non station (tipo %d), cambio rifiutato %s\n", type,
               error ? strerror(-error) : "no");
    }
    iface_flags(ifname, IFF_UP, 0);

    /* With --channel we go straight to the connect: a scan is refused with EBUSY whenever another
     * process (the phone's own supplicant, or one we started by hand) already owns the radio, and
     * the beacon told us the channel anyway. */
    unsigned freq = freqHint;
    if (freq) printf("assoc: canale imposto a %u MHz, salto la scansione\n", freq);
    int reported = 0;
    for (int attempt = 0; attempt < scanSeconds && !freq; ++attempt) {
        int error = nl_trigger_scan(fd, family);
        if (error && ++reported == 1)
            printf("assoc: TRIGGER_SCAN %s (un altro processo ha la radio: --channel lo evita)\n",
                   strerror(-error));
        usleep(1000 * 1000);
        freq = assoc_find_freq(fd, family, bssid);
    }
    if (!freq) {
        printf("assoc: %02x%02x%02x%02x%02x%02x non compare fra i BSS visti: nessun tentativo\n",
               bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
        close(fd);
        return -ENOENT;
    }
    printf("assoc: BSS %02x%02x%02x%02x%02x%02x a %u MHz, provo la passphrase\n",
           bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], freq);
    fflush(stdout);

    int error = assoc_connect(fd, family, ifindex, bssid, freq, ssid, passphrase, 20);
    if (!error && (!passphrase || !*passphrase)) {
        printf("assoc: associazione fatta; ascolto la control port per l'EAPOL\n");
        int seen = 0;
        control_port_watch(fd, 10, &seen);
        close(fd);
        printf("assoc: %d frame EAPOL sulla control port\n", seen);
        return seen ? 0 : -ENODATA;
    }
    close(fd);
    if (!error) {
        printf("assoc: CONNECT riuscito: associazione e 4-way completati, la passphrase e' giusta\n");
        return 0;
    }
    printf("assoc: CONNECT fallito (%s, %d)\n", strerror(-error), error);
    if (error == -EOPNOTSUPP || error == -EINVAL)
        printf("assoc: il driver rifiuta l'offload del 4-way con una PSK in chiaro: da qui serve "
               "il 4-way in userspace (EAPOL + NEW_KEY), non CMD_CONNECT\n");
    return error;
}

/* The 4-way handshake after a PSK-less connect: if the driver delivers EAPOL-Key frames to a
 * packet socket we can run it ourselves, which is the only path left on a driver without
 * NL80211_EXT_FEATURE_4WAY_HANDSHAKE_STA_PSK. One datagram proves it either way. */
#include <netinet/in.h>

int wifi_eapol_watch(const char *ifname, int seconds)
{
    int ifindex = ifname && *ifname ? sysfs_ifindex(ifname) : wlan_ifindex();
    if (!ifindex) return -ENODEV;
    int fd = socket(AF_PACKET, SOCK_RAW, htons(0x888e));
    if (fd < 0) return -errno;
    struct sockaddr_ll address;
    memset(&address, 0, sizeof(address));
    address.sll_family = AF_PACKET;
    address.sll_protocol = htons(0x888e);
    address.sll_ifindex = ifindex;
    if (bind(fd, (struct sockaddr *) &address, sizeof(address))) {
        int error = -errno;
        close(fd);
        return error;
    }
    printf("eapol: in ascolto dei frame 0x888e su %s per %d s\n", ifname ? ifname : "wlan0", seconds);
    fflush(stdout);
    int seen = 0;
    for (int waited = 0; waited < seconds; ++waited) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 1000) <= 0) continue;
        uint8_t frame[2048];
        ssize_t got = recv(fd, frame, sizeof(frame), 0);
        if (got < 14 + 4) continue;
        const uint8_t *eapol = frame + 14;              /* SOCK_RAW keeps the ethernet header */
        unsigned type = eapol[1];
        unsigned length = (unsigned) (eapol[2] << 8) | eapol[3];
        ++seen;
        if (type == 3 && got >= 14 + 4 + 95) {          /* EAPOL-Key */
            unsigned info = (unsigned) (eapol[5] << 8) | eapol[6];
            printf("eapol: EAPOL-Key %s%s%s%s len=%u (frame %zd B)\n",
                   (info & 0x0080) ? "1/4 " : (info & 0x0100) ? "3/4 " : "",
                   (info & 0x0008) ? "MIC " : "", (info & 0x0040) ? "INSTALL " : "",
                   (info & 0x2000) ? "SECURE " : "", length, got);
        } else {
            printf("eapol: tipo %u len=%u (frame %zd B)\n", type, length, got);
        }
        fflush(stdout);
    }
    close(fd);
    if (!seen)
        printf("eapol: nessun frame: il driver non consegna il 4-way a userspace con questa "
               "associazione\n");
    return seen ? 0 : -ENODATA;
}

/* ---------------- client role, the LDN way ----------------
 *
 * The room's AP advertises WPA2, but there is no authenticator: no EAPOL-Key is ever sent, which
 * is why the framework gives up after a few seconds. The reference implementation (kinnay/LDN)
 * joins like this, and it works against real consoles:
 *
 *   - CMD_CONNECT with the RSN IE (CCMP/PSK), PRIVACY and no passphrase;
 *   - the LDN data key (derive_data_key(server_random, password)) installed directly with
 *     CMD_NEW_KEY as a CCMP key: index 0 for the host, index 1 for broadcast;
 *   - control port on ethertype 0x88B7 (LDN), over nl80211: that is the data channel the
 *     protocol itself uses, and it is what carries the LDN frames to and from userspace.
 */
static int join_new_key(int fd, int family, int ifindex, const uint8_t *peer, unsigned keyIndex,
                        const uint8_t key[16])
{
    uint8_t inner[96];
    size_t in = 0;
    put_attr_u32(inner, &in, NL80211_KEY_CIPHER, LDN_CIPHER_CCMP);
    put_attr_u32(inner, &in, NL80211_KEY_IDX, keyIndex);
    put_attr_buf(inner, &in, NL80211_KEY_DATA, key, 16);
    uint8_t attrs[192];
    size_t off = 0;
    put_attr_u32(attrs, &off, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    if (peer) put_attr_buf(attrs, &off, NL80211_ATTR_MAC, peer, 6);
    put_attr_buf(attrs, &off, NL80211_ATTR_KEY, inner, in);
    return nl_command(fd, family, NL80211_CMD_NEW_KEY, attrs, off);
}

/* The RSN element the station announces: version 1, group CCMP, pairwise CCMP, AKM PSK,
 * capabilities 12 — byte for byte the one the reference sends. */
static const uint8_t kRsnElement[] = {
    48, 20,                         /* id, length */
    1, 0,                           /* version 1 */
    0x00, 0x0f, 0xac, 0x04,         /* group CCMP */
    1, 0, 0x00, 0x0f, 0xac, 0x04,   /* 1 pairwise, CCMP */
    1, 0, 0x00, 0x0f, 0xac, 0x02,   /* 1 akm, PSK */
    12, 0                           /* capabilities */
};

/* CONNECT for a room: RSN IE + PRIVACY + control port on the LDN ethertype. Two variants,
 * because CONTROL_PORT_OVER_NL80211 is answered with EOPNOTSUPP unless the wiphy advertises
 * NL80211_EXT_FEATURE_CONTROL_PORT_OVER_NL80211 and implements tx_control_port. */
static int join_send(int fd, int family, int ifindex, const uint8_t bssid[6], unsigned freq,
                     const char *ssid, int overNl, int plain, const uint8_t *pmk)
{
    uint8_t attrs[640];
    size_t off = 0;
    put_attr_u32(attrs, &off, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    if (freq) put_attr_u32(attrs, &off, NL80211_ATTR_WIPHY_FREQ, freq);
    put_attr_buf(attrs, &off, NL80211_ATTR_MAC, bssid, 6);
    put_attr_buf(attrs, &off, NL80211_ATTR_SSID, ssid, strlen(ssid));
    put_attr_u32(attrs, &off, NL80211_ATTR_AUTH_TYPE, NL80211_AUTHTYPE_OPEN_SYSTEM);
    /* qcacld completes the 4-way in firmware and refuses a PSK association that carries no PMK
     * (status 1025), so on this chip the room can only be entered openly: no RSN, no privacy,
     * and the protocol's own channel on the control port. */
    if (!plain) {
        put_attr_u32(attrs, &off, NL80211_ATTR_CIPHER_SUITES_PAIRWISE, LDN_CIPHER_CCMP);
        put_attr_u32(attrs, &off, NL80211_ATTR_CIPHER_SUITE_GROUP, LDN_CIPHER_CCMP);
        put_attr_u32(attrs, &off, NL80211_ATTR_AKM_SUITES, LDN_AKM_PSK);
        put_attr_buf(attrs, &off, NL80211_ATTR_IE, kRsnElement, sizeof(kRsnElement));
        put_attr_flag(attrs, &off, NL80211_ATTR_PRIVACY);
    }
    if (pmk) put_attr_buf(attrs, &off, NL80211_ATTR_PMK, pmk, 32);
    put_attr_flag(attrs, &off, NL80211_ATTR_CONTROL_PORT);
    /* 0x88b7 is the LDN ethertype; with a PMK we instead claim EAPOL, to find out whether the AP
     * runs an authenticator at all (it does not: the reference hooks the 4-way away). */
    if (pmk) put_attr_buf(attrs, &off, NL80211_ATTR_CONTROL_PORT_ETHERTYPE, "\x8e\x88", 2);
    else put_attr_buf(attrs, &off, NL80211_ATTR_CONTROL_PORT_ETHERTYPE, "\xb7\x88", 2);
    if (overNl) put_attr_flag(attrs, &off, NL80211_ATTR_CONTROL_PORT_OVER_NL80211);
    put_attr_flag(attrs, &off, NL80211_ATTR_SOCKET_OWNER);

    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        uint8_t payload[640];
    } request;
    memset(&request, 0, sizeof(request));
    memcpy(request.payload, attrs, off);
    request.nh.nlmsg_len = (unsigned) NLMSG_LENGTH(sizeof(request.gh) + off);
    request.nh.nlmsg_type = (unsigned short) family;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    request.gh.cmd = NL80211_CMD_CONNECT;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    return 0;
}

/* One read loop for the whole outcome: the ACK only says "request queued", the verdict is the
 * NL80211_CMD_CONNECT event with STATUS_CODE that follows it — often inside the same datagram,
 * so nothing may be discarded. */
static int join_wait_result(int fd, int family, int seconds, uint8_t host[6], int *sawAck)
{
    *sawAck = 0;
    for (int waited = 0; waited < seconds; ++waited) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 1000) <= 0) continue;
        static char buffer[8192];
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) continue;
        int remaining = (int) got;
        for (struct nlmsghdr *nh = (struct nlmsghdr *) buffer; NLMSG_OK(nh, (unsigned) remaining);
             nh = NLMSG_NEXT(nh, remaining)) {
            if (nh->nlmsg_type == NLMSG_ERROR) {
                const struct nlmsgerr *err = NLMSG_DATA(nh);
                if (err->error) {
                    int code = err->error < 0 ? err->error : -err->error;
                    return code;
                }
                *sawAck = 1;                     /* queued: keep waiting for the event */
                continue;
            }
            if ((int) nh->nlmsg_type != family) continue;
            const struct genlmsghdr *gh = NLMSG_DATA(nh);
            if (gh->cmd != NL80211_CMD_CONNECT) continue;
            int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
            unsigned status = 0;
            for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh +
                    NLMSG_HDRLEN + NLMSG_ALIGN(sizeof(struct genlmsghdr)));
                 attr_ok(a, length); a = attr_next(a, &length)) {
                if (attr_type(a) == NL80211_ATTR_STATUS_CODE && a->nla_len >= NLA_HDRLEN + 2)
                    memcpy(&status, attr_payload(a), 2);
                else if (attr_type(a) == NL80211_ATTR_MAC && a->nla_len >= NLA_HDRLEN + 6)
                    memcpy(host, attr_payload(a), 6);
            }
            if (status) {
                printf("join: associazione rifiutata dalla stanza (status %u)\n", status);
                return -ECONNREFUSED;
            }
            return 0;
        }
    }
    return -ETIMEDOUT;
}

/* Legacy control port: the frames are ordinary packets of the interface, so a packet socket on
 * the LDN ethertype both receives them and sends them. */
static int join_watch_packets(const char *ifname, unsigned ethertype, int seconds)
{
    int ifindex = ifname && *ifname ? sysfs_ifindex(ifname) : wlan_ifindex();
    if (!ifindex) return -ENODEV;
    int fd = socket(AF_PACKET, SOCK_RAW, htons((unsigned short) ethertype));
    if (fd < 0) return -errno;
    struct sockaddr_ll address;
    memset(&address, 0, sizeof(address));
    address.sll_family = AF_PACKET;
    address.sll_protocol = htons((unsigned short) ethertype);
    address.sll_ifindex = ifindex;
    if (bind(fd, (struct sockaddr *) &address, sizeof(address))) {
        int error = -errno;
        close(fd);
        return error;
    }
    int frames = 0;
    for (int waited = 0; waited < seconds; ++waited) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 1000) <= 0) continue;
        uint8_t frame[2048];
        ssize_t got = recv(fd, frame, sizeof(frame), 0);
        if (got <= 14) continue;
        ++frames;
        printf("join: frame 0x%04x (%zd B):", ethertype, got);
        for (ssize_t i = 14; i < got && i < 14 + 48; ++i) printf(" %02x", frame[i]);
        printf("%s\n", got > 14 + 48 ? " …" : "");
        fflush(stdout);
    }
    close(fd);
    return frames;
}

/* A refused connect leaves one account we have not read yet: the driver's own. qcacld logs the
 * reason of the failure and cfg80211 logs the status it forwards, both with the useful words
 * (wlan/hdd/sme/cfg80211). /dev/kmsg is readable by root and each open descriptor has its own
 * position, so nothing is stolen from another reader; the oldest messages are dropped by keeping
 * a rolling window of the tail. Best effort: without root it simply says so. */
static int contains_ci(const char *haystack, const char *needle)
{
    size_t length = strlen(needle);
    for (; *haystack; ++haystack) {
        size_t i = 0;
        while (i < length && haystack[i]) {
            char a = haystack[i], b = needle[i];
            if (a >= 'A' && a <= 'Z') a = (char) (a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char) (b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == length) return 1;
    }
    return 0;
}

static void join_dump_kernel_log(void)
{
    int fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        printf("join: log del kernel non leggibile (%s)\n", strerror(errno));
        return;
    }
    static char window[65536];
    static char chunk[16384];
    size_t kept = 0;
    ssize_t got;
    while ((got = read(fd, chunk, sizeof(chunk))) > 0) {
        size_t length = (size_t) got;
        if (kept + length > sizeof(window)) {
            size_t drop = kept + length - sizeof(window);
            memmove(window, window + drop, kept - drop);
            kept -= drop;
        }
        memcpy(window + kept, chunk, length);
        kept += length;
    }
    int readError = got < 0 ? errno : 0;
    close(fd);
    if (!kept) {
        printf("join: log del kernel vuoto (%s)\n",
               readError ? strerror(readError) : "nessuna riga disponibile");
        return;
    }
    static const char *keys[] = {"wlan", "qcacld", "cfg80211", "hdd_", "sme_", "wifi"};
    static char last[20][256];
    int count = 0;
    char *line = window, *end = window + kept;
    while (line < end) {
        char *newline = memchr(line, '\n', (size_t) (end - line));
        char *stop = newline ? newline : end;
        *stop = 0;
        int interesting = 0;
        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]) && !interesting; ++i)
            interesting = contains_ci(line, keys[i]);
        if (interesting) {
            /* kernel records read "<pri>,<seq>,<ts>,[<flags>;]<message>": show the message */
            const char *text = line;
            const char *semicolon = strchr(line, ';');
            if (semicolon) text = semicolon + 1;
            else {
                const char *p = line;
                for (int comma = 0; *p && comma < 3; ++p)
                    if (*p == ',') ++comma;
                if (*p) text = p;
            }
            snprintf(last[count % 20], sizeof(last[0]), "%.200s", text);
            ++count;
        }
        if (!newline) break;
        line = newline + 1;
    }
    if (!count) {
        printf("join: nel log del kernel nessuna riga di wlan/qcacld/cfg80211\n");
        return;
    }
    int shown = count < 20 ? count : 20;
    printf("join: ultime %d righe del kernel su wlan/qcacld:\n", shown);
    for (int i = 0; i < shown; ++i)
        printf("  | %s\n", last[(count - shown + i) % 20]);
}

/* The two wiphy flags that decide, before a single line of driver code runs, which CONNECT shape
 * cfg80211 is even willing to build: ATTR_PMK exists only for a driver that offloads the 4-way
 * handshake, and the netlink control port only for a driver that implements tx_control_port.
 * Both are advertised in the EXT_FEATURES bitmap of GET_WIPHY, so they can be read instead of
 * guessed from an errno. Indices from include/uapi/linux/nl80211.h (v5.10). */
#define LDN_EXT_4WAY_HANDSHAKE_STA_PSK 15
#define LDN_EXT_CONTROL_PORT_OVER_NL80211 26

static int nl_get_ext_features(int fd, int family, int ifindex, uint8_t *out, int max)
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        uint8_t attrs[16];
    } request;
    memset(out, 0, (size_t) max);
    memset(&request, 0, sizeof(request));
    size_t offset = 0;
    put_attr_u32(request.attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    request.nh.nlmsg_len = (unsigned) NLMSG_LENGTH(sizeof(request.gh) + offset);
    request.nh.nlmsg_type = (unsigned short) family;
    request.nh.nlmsg_flags = NLM_F_REQUEST;
    request.gh.cmd = NL80211_CMD_GET_WIPHY;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[131072];   /* GET_WIPHY is one big message: 8 KB truncates it */
    /* This socket is also joined to the mlme multicast group, so datagrams of unrelated events
     * arrive here too: only a message of our own family is the answer, everything else is skipped
     * instead of being read as the end of the reply. */
    for (int attempt = 0; attempt < 8; ++attempt) {
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) return -EIO;
        int remaining = (int) got;
        for (struct nlmsghdr *nh = (struct nlmsghdr *) buffer; NLMSG_OK(nh, (unsigned) remaining);
             nh = NLMSG_NEXT(nh, remaining)) {
            if (nh->nlmsg_type == NLMSG_ERROR) {
                const struct nlmsgerr *err = NLMSG_DATA(nh);
                if (!err->error) continue;            /* ACK: the reply may still be coming */
                return err->error;
            }
            if ((int) nh->nlmsg_type != family) continue;
            int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
            for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh +
                    NLMSG_HDRLEN + NLMSG_ALIGN(sizeof(struct genlmsghdr)));
                 attr_ok(a, length); a = attr_next(a, &length)) {
                if (attr_type(a) != NL80211_ATTR_EXT_FEATURES) continue;
                int len = (int) (a->nla_len - NLA_HDRLEN);
                if (len > max) len = max;
                memcpy(out, attr_payload(a), (size_t) len);
                return len;
            }
            return -ENOENT;                            /* the wiphy simply advertises none */
        }
    }
    return -ENOENT;
}

/* iw counts the bits of the bitmap from the least significant one of each byte. */
static int nl_ext_feature_isset(const uint8_t *features, int length, int index)
{
    if (index / 8 >= length) return 0;
    return (features[index / 8] >> (index % 8)) & 1;
}

/* Directed scan of one SSID on one channel. The room hides its SSID in the beacon, so only a
 * probe request that names it makes the AP answer with the real bytes; without this the connect
 * carries an SSID that never entered the driver's scan cache, and fullmac drivers refuse that
 * before touching the air. */
static int nl_trigger_scan_for(int fd, int family, int ifindex, const char *ssid, unsigned freq)
{
    uint8_t attrs[256];
    size_t offset = 0;
    put_attr_u32(attrs, &offset, NL80211_ATTR_IFINDEX, (uint32_t) ifindex);
    size_t ssidsAt = offset;
    struct nlattr ssids = {0, (unsigned short) (NL80211_ATTR_SCAN_SSIDS | NLA_F_NESTED)};
    memcpy(attrs + offset, &ssids, sizeof(ssids));
    offset += NLA_HDRLEN;
    size_t ssidLength = strlen(ssid);
    if (ssidLength > 32) ssidLength = 32;
    put_attr_buf(attrs, &offset, 0, ssid, ssidLength);
    ssids.nla_len = (unsigned short) (offset - ssidsAt);
    memcpy(attrs + ssidsAt, &ssids, sizeof(ssids));
    if (freq) {
        size_t freqsAt = offset;
        struct nlattr freqs = {0, (unsigned short) (NL80211_ATTR_SCAN_FREQUENCIES | NLA_F_NESTED)};
        memcpy(attrs + offset, &freqs, sizeof(freqs));
        offset += NLA_HDRLEN;
        put_attr_u32(attrs, &offset, 0, freq);
        freqs.nla_len = (unsigned short) (offset - freqsAt);
        memcpy(attrs + freqsAt, &freqs, sizeof(freqs));
    }
    return nl_command(fd, family, NL80211_CMD_TRIGGER_SCAN, attrs, offset);
}

/* What the scan cache holds for one BSSID: frequency, privacy bit and the SSID as the driver
 * stored it. A hidden BSS is normally cached with an empty SSID, which is exactly the mismatch a
 * fullmac connect can trip over. */
struct JoinBss {
    unsigned freq;
    int privacy;
    char ssid[33];
};

/* how many BSS the last dump carried, whatever the filter: preflight reports it */
static int sLastScanCount;

static int nl_scan_lookup(int fd, int family, const uint8_t bssid[6], struct JoinBss *out)
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
    } request;
    memset(&request, 0, sizeof(request));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh));
    request.nh.nlmsg_type = (unsigned short) family;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.gh.cmd = NL80211_CMD_GET_SCAN;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return 0;
    static char buffer[131072];
    int found = 0, seenBss = 0, printed = 0, dumpError = 0;
    /* Same trap as the wiphy probe: an unrelated multicast event can land in the middle of the
     * dump. Only NLMSG_DONE ends it; foreign messages are skipped, and the attempt cap keeps a
     * lost dump from hanging the join. */
    for (int attempt = 0; attempt < 64; ++attempt) {
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) break;
        int remaining = (int) got;
        struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
        for (; NLMSG_OK(nh, (unsigned) remaining); nh = NLMSG_NEXT(nh, remaining)) {
            if (nh->nlmsg_type == NLMSG_DONE) goto done;
            if (nh->nlmsg_type == NLMSG_ERROR) {
                const struct nlmsgerr *err = NLMSG_DATA(nh);
                dumpError = err->error;
                goto done;
            }
            if ((int) nh->nlmsg_type != family) continue;
            int length = (int) NLMSG_PAYLOAD(nh, (int) sizeof(struct genlmsghdr));
            for (const struct nlattr *a = (const struct nlattr *) ((const char *) nh +
                    NLMSG_HDRLEN + NLMSG_ALIGN(sizeof(struct genlmsghdr)));
                 attr_ok(a, length); a = attr_next(a, &length)) {
                if (attr_type(a) != NL80211_ATTR_BSS) continue;
                unsigned freq = 0, capability = 0;
                const uint8_t *seen = NULL, *ies = NULL;
                size_t iesLength = 0;
                int bssRem;
                for (const struct nlattr *b = attr_inner(a, &bssRem); attr_ok(b, bssRem);
                     b = attr_next(b, &bssRem)) {
                    switch (attr_type(b)) {
                    case NL80211_BSS_FREQUENCY:
                        if (b->nla_len >= NLA_HDRLEN + 4) memcpy(&freq, attr_payload(b), 4);
                        break;
                    case NL80211_BSS_BSSID:
                        if (b->nla_len >= NLA_HDRLEN + 6) seen = attr_payload(b);
                        break;
                    case NL80211_BSS_CAPABILITY:
                        if (b->nla_len >= NLA_HDRLEN + 2) memcpy(&capability, attr_payload(b), 2);
                        break;
                    case NL80211_BSS_INFORMATION_ELEMENTS:
                        ies = attr_payload(b);
                        iesLength = (size_t) (b->nla_len - NLA_HDRLEN);
                        break;
                    default:
                        break;
                    }
                }
                if (!freq || !seen) continue;
                char ssid[33] = "";
                if (ies && iesLength >= 2 && ies[0] == 0 && ies[1] <= 32) {
                    size_t len = ies[1];
                    if (2 + len > iesLength) len = iesLength - 2;
                    memcpy(ssid, ies + 2, len);
                    ssid[len] = 0;
                }
                ++seenBss;
                if (printed < 6) {         /* a short sample: is the room in there at all? */
                    printf("join: dump: %02x%02x%02x%02x%02x%02x %u MHz privacy=%d ssid=\"%s\"\n",
                           seen[0], seen[1], seen[2], seen[3], seen[4], seen[5], freq,
                           (int) ((capability >> 4) & 1), ssid);
                    ++printed;
                }
                if (memcmp(seen, bssid, 6)) continue;
                memset(out, 0, sizeof(*out));
                out->freq = freq;
                out->privacy = (int) ((capability >> 4) & 1);
                snprintf(out->ssid, sizeof(out->ssid), "%s", ssid);
                found = 1;
            }
        }
    }
done:
    sLastScanCount = seenBss;
    if (dumpError)
        printf("join: dump: errore %s\n", strerror(dumpError < 0 ? -dumpError : dumpError));
    else if (!seenBss && !found)
        printf("join: dump: la cache di scansione e' vuota\n");
    return found;
}

/* The end of a scan is an event, and it says more than the absence of results: NEW_SCAN_RESULTS
 * means the cache was written, SCAN_ABORTED means the radio took the scan back (the system owns
 * the scan scheduler on Android) and no amount of polling will find anything. */
static int join_wait_scan(int fd, int family, int seconds)
{
    for (int waited = 0; waited < seconds; ++waited) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 1000) <= 0) continue;
        static char buffer[8192];
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) continue;
        int remaining = (int) got;
        for (struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
             NLMSG_OK(nh, (unsigned) remaining); nh = NLMSG_NEXT(nh, remaining)) {
            if ((int) nh->nlmsg_type != family) continue;
            const struct genlmsghdr *gh = NLMSG_DATA(nh);
            if (gh->cmd == NL80211_CMD_NEW_SCAN_RESULTS) return 1;
            if (gh->cmd == NL80211_CMD_SCAN_ABORTED) return 0;
        }
    }
    return -1;
}

/* ---------------- preflight: every check that can fail before the room ---------------- */

static int path_exists(const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    fclose(file);
    return 1;
}

static int read_trimmed(const char *path, char *out, size_t cap)
{
    out[0] = 0;
    FILE *file = fopen(path, "r");
    if (!file) return -errno;
    if (!fgets(out, (int) cap, file)) out[0] = 0;
    fclose(file);
    size_t len = strlen(out);
    while (len && (out[len - 1] == '\n' || out[len - 1] == ' ' || out[len - 1] == '\t')) out[--len] = 0;
    return 0;
}

/* [ok] / [!] warning / [no] blocking, one line each: a live session answers all of them at once
 * instead of one failed run at a time. */
static int sPreflightBlocking;

static void say(int level, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    printf("%s ", level == 0 ? "[ok]" : level == 1 ? "[!] " : "[no]");
    vprintf(format, args);
    printf("\n");
    va_end(args);
    if (level == 2) ++sPreflightBlocking;
}

/* The interface name is the first thing that breaks a live session: Debian names it wlp1s0, so
 * every command that assumes wlan0 fails for a reason that has nothing to do with LDN. */
int wifi_iface_auto(char *out, size_t cap)
{
    DIR *dir = opendir("/sys/class/net");
    if (!dir) return -ENOENT;
    struct dirent *entry;
    int found = -ENODEV;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.') continue;
        char path[128];
        snprintf(path, sizeof(path), "/sys/class/net/%.32s/phy80211", entry->d_name);
        int wireless = path_exists(path);
        if (!wireless) {
            snprintf(path, sizeof(path), "/sys/class/net/%.32s/wireless", entry->d_name);
            wireless = path_exists(path);
        }
        if (!wireless) continue;
        snprintf(out, cap, "%.*s", (int) (cap - 1), entry->d_name);
        found = 0;
        break;
    }
    closedir(dir);
    return found;
}

/* Which drivers accept a connect that userspace finishes: mac80211 ones do, the fullmac ones keep
 * the four-way in firmware and answer with their own status (the phone's 1025). */
static int driver_verdict(const char *driver)
{
    static const char *const good[] = {"iwlwifi", "mt76", "mt7921", "mt7922", "mt76x2", "rtw88",
                                       "rtw89", "ath9k", "ath5k", "rt2800", "rt73", "zd1211",
                                       "rtl8xxxu", "carl9170"};
    static const char *const bad[] = {"ath10k", "ath11k", "ath12k", "qcacld", "wlan",
                                      "brcmfmac", "brcm", "mwifiex", "rtl8188eu", "rtl8812au"};
    for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); ++i)
        if (!strncmp(driver, good[i], strlen(good[i]))) return 0;
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
        if (!strncmp(driver, bad[i], strlen(bad[i]))) return 2;
    return 1;
}

/* Who else is holding the interface. The rule of one owner exists because on the phone two owners
 * left the radio unusable; here it is only a warning, because we can still stop them. */
static void check_owners(void)
{
    static const char *const names[] = {"wpa_supplicant", "NetworkManager", "connman", "iwd",
                                        "wpa_cli", "wicd", "dhcpcd"};
    DIR *dir = opendir("/proc");
    if (!dir) return;
    struct dirent *entry;
    int reported = 0;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9') continue;
        char path[64], comm[64];
        snprintf(path, sizeof(path), "/proc/%.16s/comm", entry->d_name);
        if (read_trimmed(path, comm, sizeof(comm))) continue;
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
            if (strncmp(comm, names[i], strlen(names[i]))) continue;
            if (!reported) say(1, "altri processi hanno la radio: fermali prima del join");
            printf("      %s (pid %s)\n", comm, entry->d_name);
            reported = 1;
            break;
        }
    }
    closedir(dir);
    if (!reported) say(0, "nessun gestore di rete attivo: la radio e' nostra");
}

static void check_rfkill(void)
{
    int found = 0;
    for (int i = 0; i < 12; ++i) {
        char path[96], type[32], value[8];
        snprintf(path, sizeof(path), "/sys/class/rfkill/rfkill%d/type", i);
        if (read_trimmed(path, type, sizeof(type)) || strcmp(type, "wlan")) continue;
        found = 1;
        int soft = 0, hard = 0;
        snprintf(path, sizeof(path), "/sys/class/rfkill/rfkill%d/soft", i);
        if (!read_trimmed(path, value, sizeof(value))) soft = atoi(value);
        snprintf(path, sizeof(path), "/sys/class/rfkill/rfkill%d/hard", i);
        if (!read_trimmed(path, value, sizeof(value))) hard = atoi(value);
        if (hard) say(2, "rfkill%d: radio bloccata dall'interruttore (hard) — va sbloccata a mano", i);
        else if (soft) say(2, "rfkill%d: radio bloccata via software — 'rfkill unblock all'", i);
        else say(0, "rfkill%d: radio sbloccata", i);
    }
    if (!found) say(1, "rfkill non espone nessuna radio wlan (normale se il modulo carica piu' tardi)");
}

int wifi_preflight(const char *ifname)
{
    sPreflightBlocking = 0;
    char name[32] = "";
    if (ifname && *ifname && sysfs_ifindex(ifname)) {
        snprintf(name, sizeof(name), "%.31s", ifname);
        say(0, "interfaccia %s (indicata)", name);
    } else if (!wifi_iface_auto(name, sizeof(name))) {
        say(0, "interfaccia wireless trovata: %s%s", name,
            ifname && *ifname ? " (quella indicata non esiste)" : "");
    } else {
        say(2, "nessuna interfaccia wireless: modulo non caricato, firmware mancante o radio spenta");
        printf("      controlla:  lspci -nnk | grep -A3 -i network   e   dmesg | grep -i firmware\n");
        return -ENODEV;
    }
    int ifindex = sysfs_ifindex(name);
    if (!ifindex) {
        say(2, "%s non ha un ifindex: interfaccia non utilizzabile", name);
        return -ENODEV;
    }

    /* driver in use, read from the sysfs symlink: it is the honest answer, not the marketing name */
    char path[128], link[160], driver[64] = "?";
    snprintf(path, sizeof(path), "/sys/class/net/%s/device/driver", name);
    ssize_t linkLength = readlink(path, link, sizeof(link) - 1);
    if (linkLength > 0) {
        link[linkLength] = 0;
        const char *slash = strrchr(link, '/');
        snprintf(driver, sizeof(driver), "%.63s", slash ? slash + 1 : link);
    }
    snprintf(path, sizeof(path), "/sys/class/net/%s/phy80211", name);
    int mac80211 = path_exists(path);
    int verdict = driver_verdict(driver);
    if (verdict == 0)
        say(0, "driver %s: mac80211, accetta un connect concluso da userspace", driver);
    else if (verdict == 2)
        say(2, "driver %s: fullmac, il quattro fasi resta nel firmware (come il telefono)", driver);
    else
        say(1, "driver %s: non classificato, da provare", driver);
    if (!mac80211) say(1, "manca /sys/class/net/%s/phy80211: non sembra una radio mac80211", name);

    char release[64] = "";
    if (!read_trimmed("/proc/sys/kernel/osrelease", release, sizeof(release)))
        say(0, "kernel %s", release);
    else
        say(1, "kernel: versione non leggibile");

    check_rfkill();

    char regdom[16] = "";
    if (!read_trimmed("/sys/module/cfg80211/parameters/ieee80211_regdom", regdom, sizeof(regdom)))
        say(0, "dominio regolamentare %s%s", regdom,
            strcmp(regdom, "00") ? "" : " (00 = mondiale: puo' rifiutare canali 12-13)");
    else
        say(1, "dominio regolamentare non leggibile (cfg80211 non caricato?)");

    check_owners();

    int kek, gen, m00, m12;
    ldn_keys_status(&kek, &gen, &m00, &m12);
    if (kek && gen && m12)
        say(0, "chiavi della console caricate (kek/gen/master12)");
    else
        say(1, "chiavi della console assenti: per il join basta il data key, ma senza chiavi non si "
               "puo' derivare ne' decifrare un advertisement");

    /* the wire: the same socket the join uses, so a failure here is a failure before the air */
    int fd = nl_open();
    if (fd < 0) {
        say(2, "netlink / nl80211 non disponibile (%s)", strerror(-fd));
    } else {
        int family = nl_resolve(fd);
        if (family < 0) {
            say(2, "famiglia nl80211 non risolta (%s)", strerror(-family));
        } else {
            uint8_t ext[16];
            int extLength = nl_get_ext_features(fd, family, ifindex, ext, (int) sizeof(ext));
            if (extLength > 0)
                say(0, "wiphy: PMK al firmware %s, control port via netlink %s",
                    nl_ext_feature_isset(ext, extLength, LDN_EXT_4WAY_HANDSHAKE_STA_PSK) ? "si" : "no",
                    nl_ext_feature_isset(ext, extLength, LDN_EXT_CONTROL_PORT_OVER_NL80211) ? "si"
                                                                                           : "no");
            else
                say(1, "ext features non leggibili (%s)", strerror(-extLength));

            int scanError = nl_trigger_scan(fd, family);
            if (scanError && scanError != -EBUSY)
                say(2, "TRIGGER_SCAN rifiutata (%s)", strerror(-scanError));
            else {
                int event = join_wait_scan(fd, family, 10);
                if (event == 0)
                    say(2, "la scansione e' stata ABORTITA dal sistema: qualcosa possiede la radio");
                else if (event < 0)
                    say(1, "nessun evento di fine scansione in 10 s");
                struct JoinBss dummy;
                memset(&dummy, 0, sizeof(dummy));
                nl_scan_lookup(fd, family, (const uint8_t *) "\0\0\0\0\0\0", &dummy);
                if (sLastScanCount > 0)
                    say(0, "la cache di scansione contiene %d reti: driver, firmware e radio "
                           "funzionano", sLastScanCount);
                else
                    say(2, "la cache di scansione e' vuota: driver o firmware non funzionano");
            }
        }
        close(fd);
    }

    printf("\n");
    if (sPreflightBlocking) {
        printf("preflight: %d controlli da sistemare — non e' ancora il momento di provare la stanza\n",
               sPreflightBlocking);
        return -1;
    }
    printf("preflight: tutto a posto. Prossimo comando:\n  ldndroid join <bssid> <ssid> <data-key> %s "
           "--channel <canale>\n", name);
    return 0;
}

int wifi_join(const char *ifname, const uint8_t bssid[6], const char *ssid, const uint8_t key[16],
              unsigned freq, int seconds, int plain, const uint8_t *pmk)
{
    if (!ssid || !*ssid || strlen(ssid) > 32) return -EINVAL;
    /* Debian calls it wlp1s0, not wlan0: an interface name that does not exist must not look like
     * a radio failure. Explicit name first, then whatever the kernel exposes. */
    char autoName[32];
    int ifindex = ifname && *ifname ? sysfs_ifindex(ifname) : 0;
    if (!ifindex && !wifi_iface_auto(autoName, sizeof(autoName))) {
        ifindex = sysfs_ifindex(autoName);
        if (ifindex) {
            printf("join: interfaccia %s (scelta automaticamente)\n", autoName);
            ifname = autoName;
        }
    }
    if (!ifindex) ifindex = wlan_ifindex();
    if (!ifindex) {
        printf("join: nessuna interfaccia wireless: guarda il nome con 'ip -br link' e passalo come "
               "ultimo argomento, oppure lancia prima 'preflight'\n");
        return -ENODEV;
    }
    int fd = nl_open();
    if (fd < 0) return fd;
    int family = nl_resolve(fd);
    if (family < 0) {
        close(fd);
        return family;
    }
    iface_flags(ifname, IFF_UP, 0);

    /* Read the wiphy's capabilities first: a PMK that cfg80211 will not carry, and a netlink
     * control port that does not exist, both turn the run into a test of nothing. */
    uint8_t ext[16];
    int extLength = nl_get_ext_features(fd, family, ifindex, ext, (int) sizeof(ext));
    int pmkOffload = extLength > 0 &&
                     nl_ext_feature_isset(ext, extLength, LDN_EXT_4WAY_HANDSHAKE_STA_PSK);
    int netlinkPort = extLength > 0 &&
                      nl_ext_feature_isset(ext, extLength, LDN_EXT_CONTROL_PORT_OVER_NL80211);
    if (extLength > 0)
        printf("join: wiphy: PMK al firmware %s, control port via netlink %s\n",
               pmkOffload ? "si" : "no", netlinkPort ? "si" : "no");
    else
        printf("join: wiphy: ext features non leggibili (%s), provo comunque\n",
               strerror(-extLength));
    if (pmk && !pmkOffload) {
        printf("join: --eapol impossibile su questa radio: cfg80211 costruisce ATTR_PMK solo per "
               "un driver che offloada il 4-way (ext feature 15), qui non c'e' e la richiesta "
               "muore con EINVAL prima del driver. Vado avanti senza PMK\n");
        pmk = NULL;
    }

    /* Put the room in the scan cache with its real SSID before asking to associate. The radio has
     * one scan engine, so a scan started by the system answers EBUSY: wait for it, not for us. */
    int scanError = 0;
    for (int attempt = 0; attempt < 4; ++attempt) {
        scanError = nl_trigger_scan_for(fd, family, ifindex, ssid, freq);
        if (scanError != -EBUSY) break;
        usleep(500 * 1000);
    }
    printf("join: scan diretta di %s su %u MHz: %s\n", ssid, freq ? freq : 0,
           scanError ? strerror(-scanError) : "avviata");
    if (!scanError) {
        int scanEvent = join_wait_scan(fd, family, 8);
        if (scanEvent == 1)
            printf("join: scan: completata (NEW_SCAN_RESULTS)\n");
        else if (scanEvent == 0)
            printf("join: scan: ABORTITA dal sistema (SCAN_ABORTED): la radio non lascia scandire "
                   "a noi, la cache resta com'era\n");
        else
            printf("join: scan: nessun evento di fine in 8 s\n");
    }
    struct JoinBss bss;
    memset(&bss, 0, sizeof(bss));
    int cached = 0;
    for (int attempt = 0; attempt < 10 && !cached; ++attempt) {
        usleep(400 * 1000);      /* the scan runs on another thread: poll the cache */
        cached = nl_scan_lookup(fd, family, bssid, &bss);
    }
    if (cached) {
        printf("join: cache: ssid=\"%s\" %u MHz privacy=%s\n", bss.ssid, bss.freq,
               bss.privacy ? "si" : "no");
        if (!freq) freq = bss.freq;
        if (strcmp(bss.ssid, ssid))
            printf("join: cache: la stanza e' in cache con un SSID diverso da quello richiesto\n");
        /* The beacon is the authority on whether the BSS is protected: an association whose
         * security does not match it can be refused by a fullmac before anything else matters,
         * which is what --plain looked like. Align the shape with the cache instead of arguing. */
        if (bss.privacy && plain) {
            printf("join: cache: la BSS e' protetta, --plain non c'entra: associo con RSN\n");
            plain = 0;
        } else if (!bss.privacy && !plain) {
            printf("join: cache: la BSS e' aperta, associo senza RSN\n");
            plain = 1;
        }
    } else {
        printf("join: cache: BSS assente dopo la scan diretta (provo lo stesso)\n");
    }

    uint8_t host[6];
    memcpy(host, bssid, 6);
    int overNl = extLength > 0 ? netlinkPort : 1, sawAck = 0;
    if (extLength > 0 && !netlinkPort)
        printf("join: control port via netlink assente sul wiphy, uso quella classica\n");
    int error = join_send(fd, family, ifindex, bssid, freq, ssid, overNl, plain, pmk);
    if (!error) error = join_wait_result(fd, family, 15, host, &sawAck);
    if (error == -EOPNOTSUPP && !sawAck) {
        printf("join: percorso netlink rifiutato (il wiphy non espone la feature), uso quello "
               "classico\n");
        overNl = 0;
        error = join_send(fd, family, ifindex, bssid, freq, ssid, overNl, plain, pmk);
        if (!error) error = join_wait_result(fd, family, 15, host, &sawAck);
    }
    if (error == -ECONNREFUSED) {           /* the reason was already printed with its status */
        join_dump_kernel_log();
        close(fd);
        return error;
    }
    if (error) {
        printf("join: nessun evento CONNECT con esito (%s)%s\n", strerror(-error),
               sawAck ? " — l'ACK e' arrivato, l'evento no" : "");
        join_dump_kernel_log();
        close(fd);
        return error;
    }
    printf("join: associato a %02x%02x%02x%02x%02x%02x (%s). Installo il data key LDN come chiave "
           "CCMP\n", host[0], host[1], host[2], host[3], host[4], host[5],
           overNl ? "control port via netlink" : "control port classica");

    int error0 = join_new_key(fd, family, ifindex, host, 0, key);
    int error1 = join_new_key(fd, family, ifindex, NULL, 1, key);
    printf("join: NEW_KEY indice 0 (host) %s, indice 1 (broadcast) %s\n",
           error0 ? strerror(-error0) : "ok", error1 ? strerror(-error1) : "ok");
    fflush(stdout);
    if (!overNl) {
        int frames = join_watch_packets(ifname, pmk ? 0x888e : 0x88b7, seconds);
        printf("join: %d frame LDN in %d s (percorso classico)\n", frames, seconds);
        close(fd);
        return frames > 0 ? 0 : -ENODATA;
    }
    int seen = 0;
    control_port_watch(fd, seconds, &seen);
    close(fd);
    printf("join: %d frame LDN in %d s (percorso netlink)\n", seen, seconds);
    return seen > 0 ? 0 : -ENODATA;
}
