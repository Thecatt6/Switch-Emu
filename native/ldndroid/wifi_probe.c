/* ldndroid: nl80211 capability probe. MPL-2.0 original code.
 *
 * Talks to the kernel directly (generic netlink, no libnl) so it builds against the NDK with
 * no extra dependencies: resolve the nl80211 family, dump the phys (supported interface types
 * and 2.4 GHz channels), the current interfaces (with their kernel driver from sysfs), the
 * current scan results (SSIDs/channels the radio can actually see), and check root plus the
 * system binaries the radio layer might use.
 *
 * Attribute types are always compared after masking NLA_F_NESTED/NLA_F_NET_BYTEORDER: kernels
 * flag nested nl80211 attributes inconsistently, and a strict comparison silently dropped
 * whole attribute trees (v1 of this probe reported "no 2.4 GHz channels" on such a kernel).
 */
#include "wifi_probe.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "wifi.h"

/* The kernel may OR the attribute type with NLA_F_NESTED / NLA_F_NET_BYTEORDER. */
static unsigned attr_type(const struct nlattr *a)
{
    return (unsigned) (a->nla_type & NLA_TYPE_MASK);
}

static const struct nlattr *attr_first(const struct nlmsghdr *nh, size_t headerSize, int *rem)
{
    *rem = (int) NLMSG_PAYLOAD(nh, (int) headerSize);
    return (const struct nlattr *) ((const char *) nh + NLMSG_HDRLEN + NLMSG_ALIGN(headerSize));
}

/* Walks the attributes nested inside `a` (already checked with attr_ok). */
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

static void attr_u32(const struct nlattr *a, unsigned *out) { memcpy(out, attr_payload(a), sizeof(*out)); }

/* NL80211_FREQUENCY_ATTR_FREQ is documented in MHz; some kernels report kHz. Normalize. */
static unsigned freq_mhz(unsigned raw) { return raw >= 1000000 ? raw / 1000 : raw; }

/* One generic netlink round trip with a dump request; `parse` runs per returned message. */
static int gHexDump; /* print the raw bytes of every message (diagnostics for empty dumps) */

static void print_netlink_message(const struct nlmsghdr *nh)
{
    printf("    msg: type=%u flags=0x%x len=%u  payload:", nh->nlmsg_type, nh->nlmsg_flags,
           nh->nlmsg_len);
    const unsigned char *bytes = (const unsigned char *) nh;
    for (unsigned i = 0; i < nh->nlmsg_len && i < 200; ++i) {
        printf(" %02x", bytes[i]);
    }
    printf("%s\n", nh->nlmsg_len > 200 ? " …" : "");
}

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
                int code = err->error;
        if (!code) return 0;
        return code < 0 ? code : -code; /* kernel ACK errors are already negative */
            }
            if (gHexDump) print_netlink_message(nh);
            parse(nh);
        }
        if ((nh->nlmsg_flags & NLM_F_MULTI) == 0) return 0;
    }
}

static int sAp, sMonitor, sStation, sChannels24, sScanCount;
static int sIftypeSeen[13]; /* NL80211_IFTYPE_* 0..12 */

static const char *iftype_name(unsigned type)
{
    switch (type) {
    case 1: return "ADHOC";
    case 2: return "STATION";
    case 3: return "AP";
    case 4: return "AP_VLAN";
    case 5: return "WDS";
    case 6: return "MONITOR";
    case 7: return "MESH_POINT";
    case 8: return "P2P_CLIENT";
    case 9: return "P2P_GO";
    case 10: return "P2P_DEVICE";
    case 12: return "NAN";
    default: return "?";
    }
}

/* The kernel sends each supported iftype as a FLAG attribute (nla_put_flag: len 4, no
 * payload, the iftype IS the attribute type) — some kernels add the u32 as payload.
 * Reading the payload unconditionally reads the header itself: the v4 parser bug that
 * hid the supported modes on the scsc_wlbt radio. */
static void note_iftype(const struct nlattr *t)
{
    unsigned type = attr_type(t);
    if (t->nla_len >= 8) {
        attr_u32(t, &type);
    }
    if (type < sizeof(sIftypeSeen) / sizeof(sIftypeSeen[0])) {
        if (!sIftypeSeen[type]) {
            sIftypeSeen[type] = 1;
            printf("    iftype %u = %s\n", type, iftype_name(type));
        }
        if (type == NL80211_IFTYPE_AP) sAp = 1;
        if (type == NL80211_IFTYPE_MONITOR) sMonitor = 1;
        if (type == NL80211_IFTYPE_STATION) sStation = 1;
    }
}

/* Frequency entries may be plain u32 attrs or re-wrapped in type-0 nested attrs (as this
 * Samsung scsc_wlbt driver/kernel does): scan every 4-byte aligned word of the FREQS
 * payload for MHz values instead of trusting the attribute structure. */
static void scan_freqs(const struct nlattr *freqs)
{
    int rem;
    for (const struct nlattr *f = attr_inner(freqs, &rem); attr_ok(f, rem); f = attr_next(f, &rem)) {
        const char *payload = attr_payload(f);
        size_t length = (size_t) (f->nla_len - NLA_HDRLEN);
        for (size_t offset = 0; offset + 4 <= length; offset += 4) {
            unsigned raw;
            memcpy(&raw, payload + offset, sizeof(raw));
            unsigned mhz = freq_mhz(raw);
            if (mhz >= 2412 && mhz <= 2472) { /* 2.4 GHz, channels 1..11 */
                ++sChannels24;
                printf("    canale %u (%u MHz)\n", (mhz - 2412) / 5 + 1, mhz);
            }
        }
    }
}

static void parse_band(const struct nlattr *bandNested)
{
    int rem;
    for (const struct nlattr *a = attr_inner(bandNested, &rem); attr_ok(a, rem); a = attr_next(a, &rem)) {
        if (attr_type(a) == NL80211_BAND_ATTR_FREQS) {
            scan_freqs(a);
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
        switch (attr_type(a)) {
        case NL80211_ATTR_WIPHY:
            attr_u32(a, &index);
            break;
        case NL80211_ATTR_WIPHY_NAME:
            snprintf(name, sizeof(name), "%s", (const char *) attr_payload(a));
            break;
        case NL80211_ATTR_SUPPORTED_IFTYPES: {
            int typeRem;
            for (const struct nlattr *t = attr_inner(a, &typeRem); attr_ok(t, typeRem);
                 t = attr_next(t, &typeRem)) {
                note_iftype(t);
            }
            break;
        }
        case NL80211_ATTR_WIPHY_BANDS: {
            int bandRem;
            for (const struct nlattr *b = attr_inner(a, &bandRem); attr_ok(b, bandRem);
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

static void print_driver(const char *ifname)
{
    char path[160];
    snprintf(path, sizeof(path), "/sys/class/net/%s/device/uevent", ifname);
    FILE *file = fopen(path, "r");
    if (!file) return;
    char line[256];
    while (fgets(line, sizeof(line), file)) {
        if (!strncmp(line, "DRIVER=", 7)) {
            printf("    driver: %s", line); /* the line keeps its \n */
        }
    }
    fclose(file);
}

static void parse_interface(const struct nlmsghdr *nh)
{
    char name[64] = "?";
    unsigned type = 0, phy = 0;
    int rem;
    for (const struct nlattr *a = attr_first(nh, sizeof(struct genlmsghdr), &rem);
         attr_ok(a, rem); a = attr_next(a, &rem)) {
        switch (attr_type(a)) {
        case NL80211_ATTR_IFNAME:
            snprintf(name, sizeof(name), "%s", (const char *) attr_payload(a));
            break;
        case NL80211_ATTR_IFTYPE:
            attr_u32(a, &type);
            break;
        case NL80211_ATTR_WIPHY:
            attr_u32(a, &phy);
            break;
        default:
            break;
        }
    }
    printf("  %s (phy%u, tipo %u)\n", name, phy, type);
    print_driver(name);
}

static void parse_bss(const struct nlmsghdr *nh)
{
    if (sScanCount >= 15) return; /* keep the report readable */
    int rem;
    for (const struct nlattr *a = attr_first(nh, sizeof(struct genlmsghdr), &rem);
         attr_ok(a, rem); a = attr_next(a, &rem)) {
        if (attr_type(a) != NL80211_ATTR_BSS) continue;
        unsigned freq = 0;
        const uint8_t *bssid = NULL, *ies = NULL;
        size_t iesLength = 0;
        int bssRem;
        for (const struct nlattr *b = attr_inner(a, &bssRem); attr_ok(b, bssRem); b = attr_next(b, &bssRem)) {
            switch (attr_type(b)) {
            case NL80211_BSS_FREQUENCY:
                attr_u32(b, &freq);
                break;
            case NL80211_BSS_BSSID:
                bssid = attr_payload(b);
                break;
            case NL80211_BSS_INFORMATION_ELEMENTS:
                ies = attr_payload(b);
                iesLength = (size_t) (b->nla_len - NLA_HDRLEN);
                break;
            default:
                break;
            }
        }
        char ssid[33] = "(nascosto)";
        if (ies && iesLength >= 2 && ies[0] == 0 && ies[1] <= 32 && ies[1] > 0) {
            memcpy(ssid, ies + 2, ies[1]);
            ssid[ies[1]] = 0;
        }
        const uint8_t *mac = bssid ? bssid : (const uint8_t *) "\0\0\0\0\0\0";
        unsigned mhz = freq_mhz(freq);
        if (mhz >= 2412 && mhz <= 2472) {
            printf("  %02x:%02x:%02x:%02x:%02x:%02x  canale %u (%u MHz)  \"%s\"  IEs %zu B\n",
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                   (mhz - 2412) / 5 + 1, mhz, ssid, iesLength);
        } else {
            printf("  %02x:%02x:%02x:%02x:%02x:%02x  %u MHz  \"%s\"  IEs %zu B\n",
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], mhz, ssid, iesLength);
        }
        ++sScanCount;
    }
}

/* Single (non-dump) nl80211 request: GET_WIPHY/GET_INTERFACE without the DUMP flag take a
 * different kernel path than the dump and often return the full attribute set where the dump
 * is filtered. */
static int nl80211_single(int fd, int familyId, int cmd, int attrType, const void *attrValue,
                          size_t attrLength, void (*parse)(const struct nlmsghdr *))
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        struct nlattr attr;
        char value[16];
    } request;
    memset(&request, 0, sizeof(request));
    size_t attrsSize = 0;
    if (attrType) {
        request.attr.nla_type = attrType;
        request.attr.nla_len = (unsigned short) (NLA_HDRLEN + attrLength);
        memcpy((char *) &request.attr + NLA_HDRLEN, attrValue, attrLength);
        attrsSize = NLA_ALIGN(request.attr.nla_len);
    }
    request.nh.nlmsg_len = (unsigned) (NLMSG_LENGTH(sizeof(request.gh) + attrsSize));
    request.nh.nlmsg_type = familyId;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    request.gh.cmd = cmd;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[16384];
    int parsed = 0;
    for (;;) {
        ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
        if (got <= 0) return parsed ? parsed : -errno;
        struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
        for (; NLMSG_OK(nh, (unsigned) got); nh = NLMSG_NEXT(nh, got)) {
            if (nh->nlmsg_type == NLMSG_ERROR) {
                const struct nlmsgerr *err = NLMSG_DATA(nh);
                /* an ACK (error 0) closes the exchange; a real error is reported */
                if (err->error && !parsed) return -err->error;
                return parsed;
            }
            if (gHexDump) print_netlink_message(nh);
            parse(nh);
            ++parsed;
        }
    }
}

/* Split wiphy dump, the code path `iw phy` uses: some vendor drivers fill in the full
 * attribute set only here. */
static int nl80211_split_dump(int fd, int familyId, void (*parse)(const struct nlmsghdr *))
{
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        struct nlattr attr;
    } request;
    memset(&request, 0, sizeof(request));
    request.attr.nla_type = NL80211_ATTR_SPLIT_WIPHY_DUMP;
    request.attr.nla_len = NLA_HDRLEN;
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh) + NLA_ALIGN(request.attr.nla_len));
    request.nh.nlmsg_type = familyId;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.gh.cmd = NL80211_CMD_GET_WIPHY;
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
                int code = err->error;
        if (!code) return 0;
        return code < 0 ? code : -code; /* kernel ACK errors are already negative */
            }
            if (gHexDump) print_netlink_message(nh);
            parse(nh);
        }
    }
}

static void print_file_line(const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file) return;
    char line[256];
    if (fgets(line, sizeof(line), file)) {
        printf("    %s: %s", path, line);
    }
    fclose(file);
}

static void print_link_target(const char *path)
{
    char target[256];
    ssize_t length = readlink(path, target, sizeof(target) - 1);
    if (length > 0) {
        target[length] = 0;
        printf("    %s -> %s\n", path, target);
    }
}

/* Who are we to the kernel, and what does wlan0 look like right now? */
static void print_radio_identity(void)
{
    printf("\n-- identità radio --\n");
    int fd = open("/proc/self/attr/current", O_RDONLY);
    if (fd >= 0) {
        char label[128];
        ssize_t got = read(fd, label, sizeof(label) - 1);
        if (got > 0) {
            label[got] = 0;
            printf("  SELinux: %s\n", label);
        }
        close(fd);
    }
    print_file_line("/sys/class/net/wlan0/operstate");
    print_file_line("/sys/class/net/wlan0/address");
    print_link_target("/sys/class/net/wlan0/device/driver");
    print_link_target("/sys/class/net/wlan0/device/driver/module");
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

/* A real scan request: it wakes the driver/firmware (an empty-capability dump may simply be a
 * radio napping) and its error code is a direct privilege diagnostic — without CAP_NET_ADMIN
 * the kernel refuses it with EPERM. */
static int nl80211_trigger_scan(int fd, int familyId)
{
    int ifindex = wlan_ifindex();
    if (!ifindex) return -ENODEV;
    struct {
        struct nlmsghdr nh;
        struct genlmsghdr gh;
        struct nlattr attr;
        int ifindex;
    } request;
    memset(&request, 0, sizeof(request));
    request.attr.nla_type = NL80211_ATTR_IFINDEX;
    request.attr.nla_len = NLA_HDRLEN + sizeof(request.ifindex);
    memcpy((char *) &request.attr + NLA_HDRLEN, &ifindex, sizeof(request.ifindex));
    request.nh.nlmsg_len = NLMSG_LENGTH(sizeof(request.gh) + NLA_ALIGN(request.attr.nla_len));
    request.nh.nlmsg_type = familyId;
    request.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    request.gh.cmd = NL80211_CMD_TRIGGER_SCAN;
    request.gh.version = 1;
    if (send(fd, &request, request.nh.nlmsg_len, 0) < 0) return -errno;
    static char buffer[4096];
    ssize_t got = recv(fd, buffer, sizeof(buffer), 0);
    if (got < 0) return -errno;
    struct nlmsghdr *nh = (struct nlmsghdr *) buffer;
    if (!NLMSG_OK(nh, (unsigned) got)) return -EIO;
    if (nh->nlmsg_type == NLMSG_ERROR) {
        const struct nlmsgerr *err = NLMSG_DATA(nh);
        int code = err->error;
        if (!code) return 0;
        return code < 0 ? code : -code; /* kernel ACK errors are already negative */ /* the ACK arrives as an error with code 0 */
    }
    return 0;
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
        if (attr_type(a) == CTRL_ATTR_FAMILY_ID) {
            unsigned short id;
            memcpy(&id, attr_payload(a), sizeof(id));
            return id;
        }
    }
    return -ENOENT;
}

static void scan_hw_dirs(const char *needle)
{
    static const char *const dirs[] = {"/system/bin/hw", "/vendor/bin/hw", "/system/bin", "/vendor/bin"};
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i) {
        DIR *dir = opendir(dirs[i]);
        if (!dir) continue;
        struct dirent *entry;
        while ((entry = readdir(dir))) {
            if (strstr(entry->d_name, needle)) {
                printf("    %s/%s\n", dirs[i], entry->d_name);
            }
        }
        closedir(dir);
    }
}

static int probe_binaries(void)
{
    static const struct {
        const char *path, *role;
    } bins[] = {
        {"/system/bin/wpa_supplicant", "wpa_supplicant (joiner)"},
        {"/vendor/bin/wpa_supplicant", "wpa_supplicant vendor (joiner)"},
        {"/system/bin/hw/wpa_supplicant", "wpa_supplicant hw (joiner)"},
        {"/vendor/bin/hw/wpa_supplicant", "wpa_supplicant hw vendor (joiner)"},
        {"/system/bin/hostapd", "hostapd (host)"},
        {"/vendor/bin/hostapd", "hostapd vendor (host)"},
        {"/system/bin/hw/hostapd", "hostapd hw (host)"},
        {"/vendor/bin/hw/hostapd", "hostapd hw vendor (host)"},
        {"/system/bin/iw", "iw (diagnostica)"},
        {"/vendor/bin/iw", "iw vendor (diagnostica)"},
    };
    int any = 0;
    for (unsigned i = 0; i < sizeof(bins) / sizeof(bins[0]); ++i) {
        int present = access(bins[i].path, 0 /* F_OK */) == 0;
        printf("  %-36s %s\n", bins[i].path, present ? "presente" : "assente");
        any |= present;
    }
    printf("  ricerca per nome (wpa):\n");
    scan_hw_dirs("wpa");
    printf("  ricerca per nome (hostapd):\n");
    scan_hw_dirs("hostapd");
    return any;
}

static int has_wlan_interface(void)
{
    DIR *dir = opendir("/sys/class/net");
    if (!dir) return 0;
    struct dirent *entry;
    int found = 0;
    while ((entry = readdir(dir))) {
        if (!strncmp(entry->d_name, "wlan", 4)) {
            found = 1;
            break;
        }
    }
    closedir(dir);
    return found;
}

/* uid 0 is not everything: the kernel filters nl80211 dumps (capabilities, channels,
 * interfaces) without CAP_NET_ADMIN, and su domains differ (Magisk vs KernelSU/APatch). The
 * effective capability set is the first thing to look at when a report comes back empty. */
static void print_caps(void)
{
    FILE *file = fopen("/proc/self/status", "r");
    if (!file) return;
    char line[256];
    unsigned long long effective = 0;
    while (fgets(line, sizeof(line), file)) {
        if (!strncmp(line, "CapEff:", 7)) {
            effective = strtoull(line + 7, NULL, 16);
        }
    }
    fclose(file);
    printf("CapEff: %016llx  → CAP_NET_ADMIN(%d): %s, CAP_NET_RAW(%d): %s\n", effective,
           12, (effective >> 12) & 1 ? "sì" : "NO", 13, (effective >> 13) & 1 ? "sì" : "no");
    if (!((effective >> 12) & 1)) {
        printf("  senza CAP_NET_ADMIN il kernel FILTRA i dump nl80211: capability e canali\n");
        printf("  appaiono vuoti anche da root. È una limitazione del dominio di su (KernelSU/APatch\n");
        printf("  su kernel vendor), non della radio: si risolve eseguendo il demone in un dominio\n");
        printf("  privilegiato o via 'su -mm'/'adb root' dove disponibile.\n");
    }
}

/* A powered-off chip registers an empty wiphy (no capabilities, no interfaces): several
 * reports of "the radio can do nothing" were just the Wi-Fi turned off. With root the probe
 * enables it and waits for wlan0 instead of reporting a verdict on a sleeping radio. */
static void ensure_wifi_on(void)
{
    if (has_wlan_interface()) {
        printf("\n-- stato radio --\n  interfaccia wlan presente: Wi-Fi acceso, procedo\n");
        return;
    }
    printf("\n-- stato radio --\n  Wi-Fi spento (nessuna wlan in /sys/class/net): provo ad accenderlo…\n");
    int enabled = -1;
    if (access("/system/bin/svc", 0 /* F_OK */) == 0) {
        enabled = system("svc wifi enable");
    }
    if (enabled != 0 && access("/system/bin/cmd", 0 /* F_OK */) == 0) {
        system("cmd wifi set-wifi-enabled enabled");
    }
    for (int second = 0; second < 12; ++second) {
        if (has_wlan_interface()) {
            printf("  wlan0 disponibile dopo %d s: procedo (aspetto 2 s che il driver registri le capability…)\n",
                   second + 1);
            sleep(2);
            return;
        }
        sleep(1);
    }
    printf("  wlan0 non è comparsa in 12 s: il report qui sotto può risultare vuoto. Accendi il Wi-Fi e riprova.\n");
}

int wifi_probe_report(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("== ldndroid probe ==\n");
    printf("root: %s (uid %d)\n", geteuid() == 0 ? "sì" : "no", geteuid());
    struct utsname kernel;
    if (uname(&kernel) == 0) {
        printf("kernel: %s %s\n", kernel.release, kernel.machine);
    }
    print_caps();
    ensure_wifi_on();
    print_radio_identity();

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
    memset(sIftypeSeen, 0, sizeof(sIftypeSeen));
    int error = nl80211_dump(fd, family, NL80211_CMD_GET_WIPHY, parse_wiphy);
    if (error) printf("GET_WIPHY: errore %s\n", strerror(-error));
    if (!sAp && !sMonitor && !sStation && !sChannels24) {
        printf("  dump vuoto: provo una scan reale per svegliare il driver (e verificare i privilegi)…\n");
        int scanError = nl80211_trigger_scan(fd, family);
        if (scanError) {
            printf("  TRIGGER_SCAN: errore %s\n", strerror(-scanError));
        } else {
            printf("  TRIGGER_SCAN accettato: il percorso COMANDI di nl80211 funziona. Attendo 4 s…\n");
            sleep(4);
        }
        sAp = sMonitor = sStation = sChannels24 = 0;
        error = nl80211_dump(fd, family, NL80211_CMD_GET_WIPHY, parse_wiphy);
        if (error) printf("GET_WIPHY (2o tentativo): errore %s\n", strerror(-error));
    }
    if (!sAp && !sMonitor && !sStation && !sChannels24) {
        printf("  ancora vuoto: stesso dump con i byte grezzi (diagnostica)…\n");
        gHexDump = 1;
        nl80211_dump(fd, family, NL80211_CMD_GET_WIPHY, parse_wiphy);
        if (!sAp && !sMonitor && !sStation && !sChannels24) {
            printf("  provo il GET singolo, percorso non-dump…\n");
            int single = nl80211_single(fd, family, NL80211_CMD_GET_WIPHY, 0, NULL, 0, parse_wiphy);
            if (single < 0) printf("  GET_WIPHY singolo: errore %s\n", strerror(-single));
        }
        if (!sAp && !sMonitor && !sStation && !sChannels24) {
            printf("  provo lo split dump (il percorso che usa 'iw phy')…\n");
            int split = nl80211_split_dump(fd, family, parse_wiphy);
            if (split < 0) printf("  split dump: errore %s\n", strerror(-split));
        }
        gHexDump = 0;
    }
    printf("\n-- interfacce esistenti --\n");
    error = nl80211_dump(fd, family, NL80211_CMD_GET_INTERFACE, parse_interface);
    if (error) printf("GET_INTERFACE: errore %s\n", strerror(-error));
    int ifindex = wlan_ifindex();
    if (ifindex) {
        printf("  GET_INTERFACE singolo su wlan0 (ifindex %d):\n", ifindex);
        int single = nl80211_single(fd, family, NL80211_CMD_GET_INTERFACE, NL80211_ATTR_IFINDEX,
                                    &ifindex, sizeof(ifindex), parse_interface);
        if (single < 0) printf("    errore %s\n", strerror(-single));
    }
    printf("\n-- reti visibili (scan corrente, prime 15) --\n");
    sScanCount = 0;
    error = nl80211_dump(fd, family, NL80211_CMD_GET_SCAN, parse_bss);
    if (error) printf("GET_SCAN: errore %s\n", strerror(-error));
    if (!sScanCount) {
        sleep(3); /* the accepted scan may still be landing */
        error = nl80211_dump(fd, family, NL80211_CMD_GET_SCAN, parse_bss);
        if (error) printf("GET_SCAN (2o tentativo): errore %s\n", strerror(-error));
    }
    if (!sScanCount) printf("  (nessuna rete in cache)\n");
    close(fd);

    printf("\n-- scan LDN (M2: beacon \"Nintendo\" via nl80211) --\n");
    {
        struct WifiRoom rooms[8];
        memset(rooms, 0, sizeof(rooms)); /* never print stale stack memory again */
        int found = wifi_scan_rooms(rooms, 8);
        if (found < 0) {
            printf("scan: errore %s\n", strerror(-found));
        }
        if (found < 0 || (!found && !wifi_last_scan_networks())) {
            printf("cache scan vuota o inaffidabile: passo alla cattura monitor (M2b, ~12 s)…\n");
            memset(rooms, 0, sizeof(rooms));
            found = wifi_monitor_rooms(rooms, 8, 12);
            if (found < 0) {
                printf("monitor: errore %s\n", strerror(-found));
                found = 0;
            }
        }
        if (found > 8) found = 8; /* defensive: a count can never exceed the array */
        if (!found) {
            printf("nessuna stanza LDN trovata: con la Stanza diretta aperta sulla Switch\n");
            printf("(Centro Pokémon → Wireless Club) il beacon \"Nintendo\" deve comparire qui.\n");
        }
        for (int i = 0; i < found; ++i) {
            printf("LDN_ROOM %02x%02x%02x%02x%02x%02x ch=%d raw=%s\n",
                   rooms[i].bssid[0], rooms[i].bssid[1], rooms[i].bssid[2],
                   rooms[i].bssid[3], rooms[i].bssid[4], rooms[i].bssid[5],
                   rooms[i].channel, rooms[i].iesHex);
        }
    }

    printf("\n-- binari di sistema --\n");
    int bins = probe_binaries();

    printf("\n-- verdetto --\n");
    if (!sAp && !sMonitor && !sStation && !sChannels24) {
        printf("capability ancora vuote dopo dump/GET singolo/split dump. Il percorso COMANDI funziona\n");
        printf("(TRIGGER_SCAN), quindi il problema è solo nel percorso DUMP di questo driver vendor:\n");
        printf("guarda i byte grezzi più sopra — se i messaggi arrivano senza attributi si aggira\n");
        printf("leggendo la radio via singoli GET e comandi, senza dump.\n");
        printf("Cause residue: dominio SELinux del vendor sui dump (confronta il contesto in alto),\n");
        printf("o driver che popola gli attributi solo con la radio completamente inizializzata.\n");
    }
    printf("2.4 GHz canali 1-11: %s (%u trovati)\n", sChannels24 ? "sì" : "no", sChannels24);
    if (sAp && sChannels24) {
        printf("modalità host (AP): possibile (advertisement nei beacon: da verificare sul campo)\n");
    } else if (sAp || sStation || sMonitor) {
        printf("modalità host (AP): %s\n", sAp ? "possibile su questa radio, canali da confermare" : "no (ma station/monitor sì)");
    } else {
        printf("modalità host (AP): NON possibile su questa radio\n");
    }
    if (sMonitor) {
        printf("modalità joiner (scan beacon custom): probabile (da verificare sul campo)\n");
    } else if (sStation) {
        printf("modalità joiner: via scan standard/wpa_supplicant (limitata)\n");
    } else {
        printf("modalità joiner: da determinare\n");
    }
    if (bins) {
        printf("wpa_supplicant/hostapd: presenti nel sistema — il demone li userà (M2/M3)\n");
    } else {
        printf("hostapd/wpa_supplicant assenti: il demone userà nl80211 diretto (START_AP / CONNECT)\n");
        printf("oppure binari statici nell'APK.\n");
    }
    return (sAp || sMonitor) && sChannels24 ? 0 : 1;
}
