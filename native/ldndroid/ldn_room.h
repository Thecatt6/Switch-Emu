/* LDN room hosting on the phone's Wi-Fi: our static hostapd, advertisement via
 * nl80211 CMD_FRAME, authentication over ethernet-type 0x88b7 (AF_PACKET) and the
 * UDP session on port 12345. Mirrors GB-Link's ldn_host.c (AGPL-3.0) with Linux
 * primitives replacing esp_wifi. MPL-2.0 original code for the Linux-specific parts. */
#ifndef LDNDROID_LDN_ROOM_H
#define LDNDROID_LDN_ROOM_H

#include <stddef.h>
#include <stdint.h>

/* FRLG Direct Corner values, from GB-Link pia_bridge.c. */
#define LDN_FRLG_COMM_ID 0x01006fa0233f8000ULL
#define LDN_FRLG_SCENE_ID 22287
#define LDN_FRLG_APP_VERSION 88
#define LDN_FRLG_MAX_MEMBERS 6

typedef struct {
    uint64_t communication_id;
    uint16_t scene_id;
    int channel;       /* 1, 6 or 11 */
    int app_version;
    int maximum;
    const char *host_name;
    const uint8_t *app_data;
    int app_data_len;
    int visible;       /* 1: broadcast the SSID (phone tests); 0: hidden, like a Switch */
    int adv_type;      /* advertisement encryption: 3 = AES-GCM (default), 1 = plain */
    int addr3_broadcast; /* 1: addr3 = ff:ff:ff:ff:ff:ff (what GB-Link sends), 0 = BSSID */
    int ldn_version;   /* LDN protocol version announced (0 = 4, the 20.x value) */
    int adv_tx_monitor; /* 1: send the advertisement by injecting on a monitor interface */
    int adv_tx_vendor;  /* 1: send it with qcacld's SENDACTIONFRAME driver command */
} ldn_room_config_t;

/* Starts the room: hostapd, advertisement, auth listener, UDP socket. 0 ok.
 * Requires the four prod.keys (kek/gen/master12) to be stored already. */
int ldn_room_start(const ldn_room_config_t *cfg);
void ldn_room_stop(void);
int ldn_room_running(void);
const char *ldn_room_ip(void);
/* The 16 SSID bytes we generated (the Pia netId derives from them). */
void ldn_room_ssid(uint8_t out[16]);

/* Events (member joined/left, errors) as one text line; UDP datagrams from room
 * members. In serve mode these are wired to the mGBA link; standalone prints. */
void ldn_room_set_event(void (*fn)(const char *line));
void ldn_room_set_udp_in(void (*fn)(const uint8_t ip[4], const uint8_t *data, size_t len));
/* A datagram the game wants on the air (from the serial LDN_UDP path). */
int ldn_room_udp_out(const char *ipText, const uint8_t *data, size_t len);

/* Diagnostic: sends `count` advertisement frames back to back and reports how much the
 * interface's transmit counter moved. A driver that accepts the frame and drops it shows a
 * delta near zero, which is invisible from the send path (dont_wait_ack gives no status). */
int ldn_room_adv_probe(int count, unsigned *delta);

/* The action frame as it goes on the air (24-byte header + advertisement body), for a log
 * dump: used to compare our bytes with a capture. Returns the length, 0 if the room is down. */
size_t ldn_room_adv_frame(uint8_t *out, size_t cap);

/* Loads keys from "name=32hex" lines (kek/gen/master00/master12) — the standalone
 * test path. Never logs values. 0 ok. */
int ldn_room_load_keys_file(const char *path);

#endif
