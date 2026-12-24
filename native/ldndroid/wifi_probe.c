/* ldndroid: nl80211 capability probe. MPL-2.0 original code.
 *
 * Talks to the kernel directly (generic netlink, no libnl) so it builds against the NDK with
 * no extra dependencies: resolve the nl80211 family, dump the phys (supported interface types
 * and 2.4 GHz channels) and the current interfaces, then check root and the system binaries
 * the radio layer will shell out to (wpa_supplicant for joining, hostapd for hosting).
 */
#include "wifi_probe.h"

#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static const struct nlattr *attr_first(const struct nlmsghdr *nh, size_t headerSize, int *rem)
{
    *rem = (int) NLMSG_PAYLOAD(nh, (int) headerSize);
    return (const struct nlattr *) ((const char *) nh + NLMSG_HDRLEN + NLMSG_ALIGN(headerSize));
}

static const struct nlattr *attr_next(const struct nlattr *a, int *rem)
{
    *rem -= NLMSG_ALIGN(a->nla_len);
    return (const struct nlattr *) ((const char *) a + NLA_ALIGN(a->nla_len));
}

static int attr_ok(const struct nlattr *a, int rem)
{
    return rem >= (int) sizeof(*a) && a->nla_len >= sizeof(*a) && a->nla_len <= rem;
}

static const void *attr_payload(const struct nlattr *a) { return (const char *) a + NLA_HDRLEN; }

/* One generic netlink round trip with a dump request; `parse` runs per returned message. */
static int nl80211_dump(int fd, int familyId, int cmd, void (*parse)(const struct nlmsghdr *))
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        char attrs[64];
    } request;
    memset(&request, 0, sizeof(request));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh));
    request.nh.nlmsg_type = familyId;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.gh.cmd = cmd;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[65536];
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
            parse(nh);
        }
        if ((nh->nlmsg_flags & NLM_F_MULTI) == 0) return 0;
    }
}

static int sAp, sMonitor, sStation, sChannels24;

static void parse_band(const struct nlattr *bandNested)
{
    int rem = (int) (bandNested->nla_len - NLA_HDRLEN);
    const char *base = (const char *) attr_payload(bandNested);
    for (const struct nlattr *a = (const struct nlattr *) base; attr_ok(a, rem);
         a = attr_next(a, &rem)) {
        if (a->nla_type == NL80211_BAND_ATTR_FREQS) {
            int freqRem = (int) (a->nla_len - NLA_HDRLEN);
            const char *freqBase = (const char *) attr_payload(a);
            for (const struct nlattr *f = (const struct nlattr *) freqBase; attr_ok(f, freqRem);
                 f = attr_next(f, &freqRem)) {
                if (f->nla_type == NL80211_FREQUENCY_ATTR_FREQ) {
                    unsigned kHz;
                    memcpy(&kHz, attr_payload(f), sizeof(kHz));
                    if (kHz >= 2412000 && kHz <= 2472000) {
                        ++sChannels24; /* 2.4 GHz, channels 1..11 */
                        printf("    canale %u (%u MHz)%s\n", (unsigned) ((kHz - 2412000) / 5000 + 1),
                               kHz / 1000, "");
                    }
                }
            }
        }
    }
}

static void parse_wiphy(const struct nlmsghdr *nh)
{
    unsigned index = 0;
    char name[64] = "?";
    int rem;
    for (const struct nlattr *a = attr_first(nh, sizeof(struct genlmsghdr), &rem);
         attr_ok(a, rem); a = attr_next(a, &rem)) {
        switch (a->nla_type) {
        case NL80211_ATTR_WIPHY:
            memcpy(&index, attr_payload(a), sizeof(index));
            break;
        case NL80211_ATTR_WIPHY_NAME:
            snprintf(name, sizeof(name), "%s", (const char *) attr_payload(a));
            break;
        case NL80211_ATTR_SUPPORTED_IFTYPES: {
            int typeRem = (int) (a->nla_len - NLA_HDRLEN);
            const char *typeBase = (const char *) attr_payload(a);
            for (const struct nlattr *t = (const struct nlattr *) typeBase; attr_ok(t, typeRem);
                 t = attr_next(t, &typeRem)) {
                if (t->nla_type == NL80211_IFTYPE_AP) sAp = 1;
                if (t->nla_type == NL80211_IFTYPE_MONITOR) sMonitor = 1;
                if (t->nla_type == NL80211_IFTYPE_STATION) sStation = 1;
            }
            break;
        }
        case NL80211_ATTR_WIPHY_BANDS: {
            int bandRem = (int) (a->nla_len - NLA_HDRLEN);
            const char *bandBase = (const char *) attr_payload(a);
            for (const struct nlattr *b = (const struct nlattr *) bandBase; attr_ok(b, bandRem);
                 b = attr_next(b, &bandRem)) {
                parse_band(b);
            }
            break;
        }
        default:
            break;
        }
    }
    printf("  phy%u \"%s\": AP=%s monitor=%s station=%s\n", index, name,
           sAp ? "sì" : "no", sMonitor ? "sì" : "no", sStation ? "sì" : "no");
}

static void parse_interface(const struct nlmsghdr *nh)
{
    char name[64] = "?";
    unsigned type = 0, phy = 0;
    int rem;
    for (const struct nlattr *a = attr_first(nh, sizeof(struct genlmsghdr), &rem);
         attr_ok(a, rem); a = attr_next(a, &rem)) {
        switch (a->nla_type) {
        case NL80211_ATTR_IFNAME:
            snprintf(name, sizeof(name), "%s", (const char *) attr_payload(a));
            break;
        case NL80211_ATTR_IFTYPE:
            memcpy(&type, attr_payload(a), sizeof(type));
            break;
        case NL80211_ATTR_WIPHY:
            memcpy(&phy, attr_payload(a), sizeof(phy));
            break;
        default:
            break;
        }
    }
    printf("  %s (phy%u, tipo %u)\n", name, phy, type);
}

static int nl80211_family_id(int fd)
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
    for (const struct nlattr *a = attr_first(nh, sizeof(struct genlmsghdr), &rem);
         attr_ok(a, rem); a = attr_next(a, &rem)) {
        if (a->nla_type == CTRL_ATTR_FAMILY_ID) {
            unsigned short id;
            memcpy(&id, attr_payload(a), sizeof(id));
            return id;
        }
    }
    return -ENOENT;
}

static int probe_binaries(void)
{
    static const struct {
        const char *path, *role;
    } bins[] = {
        {"/system/bin/wpa_supplicant", "wpa_supplicant (joiner)"},
        {"/vendor/bin/wpa_supplicant", "wpa_supplicant vendor (joiner)"},
        {"/system/bin/hostapd", "hostapd (host)"},
        {"/vendor/bin/hostapd", "hostapd vendor (host)"},
        {"/system/bin/iw", "iw (diagnostica)"},
    };
    int any = 0;
    for (unsigned i = 0; i < sizeof(bins) / sizeof(bins[0]); ++i) {
        int present = access(bins[i].path, 0 /* F_OK */) == 0;
        printf("  %-34s %s\n", bins[i].path, present ? "presente" : "assente");
        any |= present;
    }
    return any;
}

int wifi_probe_report(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("== ldndroid probe ==\n");
    printf("root: %s (uid %d)\n", geteuid() == 0 ? "sì" : "no", geteuid());

    int fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    if (fd < 0) {
        printf("netlink: errore %s\n", strerror(errno));
        return 1;
    }
    struct timeval tv = {3, 0}; /* a radio probe must never hang waiting for a dump */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    int family = nl80211_family_id(fd);
    if (family < 0) {
        printf("nl80211 family: errore %s\n", strerror(-family));
        close(fd);
        return 1;
    }

    printf("\n-- radio (nl80211) --\n");
    sAp = sMonitor = sStation = sChannels24 = 0;
    int error = nl80211_dump(fd, family, NL80211_CMD_GET_WIPHY, parse_wiphy);
    if (error) printf("GET_WIPHY: errore %s\n", strerror(-error));
    printf("\n-- interfacce esistenti --\n");
    error = nl80211_dump(fd, family, NL80211_CMD_GET_INTERFACE, parse_interface);
    if (error) printf("GET_INTERFACE: errore %s\n", strerror(-error));
    close(fd);

    printf("\n-- binari di sistema --\n");
    probe_binaries();

    printf("\n-- verdetto --\n");
    printf("2.4 GHz canali 1-11: %s\n", sChannels24 ? "sì" : "no");
    if (sAp && sChannels24) {
        printf("modalità host (AP): possibile (l'advertisement custom resta da verificare)\n");
    } else {
        printf("modalità host (AP): NON possibile su questa radio\n");
    }
    if (sMonitor) {
        printf("modalità joiner (scan beacon custom): probabile (da verificare sul campo)\n");
    } else {
        printf("modalità joiner: solo via scan standard/iw (limitata)\n");
    }
    return (sAp || sMonitor) && sChannels24 ? 0 : 1;
}
