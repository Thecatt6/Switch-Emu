/* ldndroid: radio scan engine (M2). MPL-2.0 original code.
 *
 * Triggers an nl80211 scan on wlan0 (the framework-managed interface: commands work on it,
 * as verified on the target device) and collects the cached results (GET_SCAN), extracting
 * every beacon with the LDN room SSID. The result cache of some vendor drivers is picky about
 * who reads it; if it stays empty the fallback (next milestone) is a dedicated monitor
 * interface — the radio reports MONITOR support.
 */
#ifndef LDNDROID_WIFI_H
#define LDNDROID_WIFI_H

#include <stddef.h>
#include <stdint.h>

struct WifiRoom {
    uint8_t bssid[6];
    int channel;
    char ssid[33];
    /* The beacon IEs after the SSID (vendor IEs and co.), hex encoded, room payload inside. */
    char iesHex[520];
};

/* One scan round trip; returns the number of LDN rooms found (at most `max`), or a negative
 * errno on failure. Also fills `out` with the rooms. Diagnostics go to stdout. */
int wifi_scan_rooms(struct WifiRoom *out, int max);

/* M2b: dedicated monitor interface + raw beacon capture (AF_PACKET), hopping channels
 * 1..11 for `seconds`. Bypasses the vendor scan-results cache entirely — the ESP32-like
 * path. Same return convention as wifi_scan_rooms. */
int wifi_monitor_rooms(struct WifiRoom *out, int max, unsigned seconds);

/* Sniffs the LDN advertisement action frames themselves (not the beacons) on 1/6/11, or on
 * `channel` if > 0, or on the current channel without retuning if `channel` is 0 (a chip that
 * refuses to retune can still be listened to while our room holds the radio). A real console's room is the ground truth to compare our own frame with.
 * Returns how many LDN advertisements were seen, or a negative errno. */
int wifi_sniff_adv(unsigned seconds, int channel);

/* Protects an interface from ever being converted to monitor: called with "wlan0" while the
 * room is up, so a scan can never take the AP down. */
void wifi_protect_interface(const char *name);

/* Transmitting the advertisement from a monitor interface instead of CMD_FRAME. Measured on
 * the field device: CMD_FRAME on the AP interface returns success and nothing reaches the air
 * (verified with the sniffer), while the monitor interface receives fine. So this path builds
 * a radiotap header and injects the action frame on that interface.
 * Returns 0 on success, negative errno otherwise. The interface is set up on first use. */
int wifi_monitor_tx_open(void);
int wifi_monitor_tx(const uint8_t *frame, size_t length);
void wifi_monitor_tx_close(void);
int wifi_monitor_tx_active(void);

/* Watches the monitor interface we transmit from, for `seconds`, and counts what we really put
 * on the air. Requires wifi_monitor_tx_open(). Returns the number of our advertisements seen. */
int wifi_sniff_own_adv(unsigned seconds);

/* M3a: start an AP through the system's vendor hostapd (VERIFIED on scsc_wlbt: real beacons
 * visible from other devices). Config and log live in /data/local/tmp; the Wi-Fi framework
 * is disabled for the test and re-enabled afterwards. 0 = AP-ENABLED seen. */
int wifi_ap_test(unsigned seconds);

/* M3b: transmit one raw 802.11 management frame from the interface (nl80211 CMD_FRAME).
 * Used for the room's advertisement action frames. freq 0 = current channel.
 * 0 = sent. */
int wifi_send_frame(const uint8_t *frame, size_t len, unsigned freq);
/* qcacld's Android "DRIVER" command path (SIOCDEVPRIVATE + 1) with the vendor SENDACTIONFRAME
 * command: the driver builds the 802.11 header itself and aborts in-flight scans before sending.
 * `body` is the action frame payload (category 127 + OUI ...), without any 802.11 header. */
int wifi_drv_command(const char *iface, const char *command, size_t length, char *reply,
                     size_t replySize, int *usedLen);
int wifi_drv_command_ex(const char *iface, const char *command, size_t length, char *reply,
                        size_t replySize, int *usedLen, int cmdNumber);
void wifi_set_tx_iface(const char *name);
int wifi_iface_up(const char *name);
int wifi_iface_mac(const char *name, uint8_t mac[6]);
int wifi_iface_type(const char *name, int *type);
int wifi_set_iface_type_name(const char *name, const char *typeName);
int wifi_iface_type_from_name(const char *typeName);
int wifi_assoc(const char *ifname, const uint8_t bssid[6], const char *ssid,
               const char *passphrase, int scanSeconds, unsigned freqHint);
int wifi_eapol_watch(const char *ifname, int seconds);
/* Everything that can fail before the room: interface (auto-detected), driver, rfkill, other owners
 * of the radio, regulatory domain, console keys, nl80211 family, and one real scan. Returns 0 when
 * the next thing to do is the join itself. */
int wifi_preflight(const char *ifname);

/* First interface with a phy80211/wireless node, or -ENODEV. */
int wifi_iface_auto(char *out, size_t cap);

int wifi_join(const char *ifname, const uint8_t bssid[6], const char *ssid, const uint8_t key[16],
              unsigned freq, int seconds, int plain, const uint8_t *pmk);
/* set only by --force: allows the destructive channel ladder (down wlan0, disable Wi-Fi) */
extern int sAllowChannelLadder;
const char *wifi_iface_type_name(int type);
const char *wifi_tx_iface(void);
int wifi_vendor_send_action(const char *iface, const uint8_t *body, size_t len, int channel,
                            const uint8_t bssid[6]);
/* Which attribute set the driver accepted for CMD_FRAME (-1 until one works). */
int wifi_send_frame_path(void);
const char *wifi_send_frame_path_name(void);

/* Number of networks seen in the last scan (diagnostic). */
int wifi_last_scan_networks(void);

#endif
