/* ldndroid: LDN_* command dispatch. MPL-2.0 original code, responses kept byte-compatible
 * with GB-Link's ldn_control.c. */
#include "dispatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <errno.h>

#include "ldn_wire.h"
#include "ldn_keys.h"
#include "ldn_appdata.h"
#include "ldn_pia_bridge.h"
#include "ldn_room.h"
#include "wifi.h"

/* ldndroid: the firmware keeps keys in NVS; we keep them in memory for the daemon's lifetime
 * until the secure-storage milestone. Never logged, never returned. */
#define LDND_KEY_SLOTS 4
static const char *const kKeyNames[LDND_KEY_SLOTS] = {"kek", "gen", "master00", "master12"};
static uint8_t sKeys[LDND_KEY_SLOTS][16];

/* LDN_PING counters (frames seen on the radio). The radio session is M3+: start at zero. */
static unsigned sPingTxAck, sPingRxAck, sPingRejected;

void ldnd_keys_status(bool *kek, bool *gen, bool *master00, bool *master12)
{
    if (kek) *kek = sKeys[0][0] | sKeys[0][15];
    if (gen) *gen = sKeys[1][0] | sKeys[1][15];
    if (master00) *master00 = sKeys[2][0] | sKeys[2][15];
    if (master12) *master12 = sKeys[3][0] | sKeys[3][15];
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void handle_key(const char *line)
{
    const char *rest = line + strlen("LDN_KEY ");
    const char *space = strchr(rest, ' ');
    if (!space) {
        ldn_wire_printf("LDN_KEY_BAD format\n");
        return;
    }
    size_t nameLength = (size_t) (space - rest);
    if (nameLength >= 16) {
        ldn_wire_printf("LDN_KEY_BAD format\n");
        return;
    }
    char name[16];
    memcpy(name, rest, nameLength);
    name[nameLength] = 0;
    const char *hex = space + 1;
    if (strlen(hex) != 32) {
        ldn_wire_printf("LDN_KEY_BAD format\n");
        return;
    }
    int slot = -1;
    for (int i = 0; i < LDND_KEY_SLOTS; ++i) {
        if (!strcmp(name, kKeyNames[i])) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        ldn_wire_printf("LDN_KEY_BAD name\n");
        return;
    }
    uint8_t value[16];
    for (int i = 0; i < 16; ++i) {
        int hi = hex_nibble(hex[2 * i]), lo = hex_nibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            ldn_wire_printf("LDN_KEY_BAD hex\n");
            return;
        }
        value[i] = (uint8_t) (hi << 4 | lo);
    }
    memcpy(sKeys[slot], value, 16);
    /* ldndroid: the same values feed the LDN key ladder (M4). */
    static const char *const kLadderNames[LDND_KEY_SLOTS] = {"aes_kek_generation_source",
                                                            "aes_key_generation_source",
                                                            "master_key_00", "master_key_12"};
    ldn_keys_store(kLadderNames[slot], value);
    ldn_wire_printf("LDN_KEY_OK %s\n", name);
}

void ldnd_dispatch(const char *line)
{
    if (!strcmp(line, "LDN_BINARY") || !strcmp(line, "LDN_HELLO")) {
        ldn_wire_enable();
        return;
    }
    if (!strncmp(line, "LDN_BEGIN ", 10)) {
        char *end = NULL;
        uint32_t id = (uint32_t) strtoul(line + 10, &end, 16);
        if (!end || *end || !id || strlen(line + 10) != 8) {
            ldn_wire_printf("LDN_ERROR INVALID_SESSION\n");
            return;
        }
        ldn_wire_session(id);
        ldn_wire_printf("LDN_BEGUN\n");
        return;
    }
    if (!strncmp(line, "LDN_SCAN", 8) && (!line[8] || line[8] == ' ')) {
        /* M2: one nl80211 scan; every Switch LDN room in range goes out as an LDN_ROOM event
         * (the room's advertisement body needs the keys to decode: M4). If the vendor
         * scan-results cache stays empty (as seen on scsc_wlbt), fall back to the monitor
         * capture (M2b), which reads the beacons off the air directly. */
        struct WifiRoom rooms[8];
        memset(rooms, 0, sizeof(rooms));
        int found = wifi_scan_rooms(rooms, 8);
        if (found < 0) {
            printf("dispatch: scan fallita (%s)\n", strerror(-found));
            found = 0;
        }
        if (!found && !wifi_last_scan_networks()) {
            printf("dispatch: cache scan vuota, cattura via monitor (M2b)…\n");
            memset(rooms, 0, sizeof(rooms));
            found = wifi_monitor_rooms(rooms, 8, 12);
            if (found < 0) found = 0;
        }
        if (found > 8) found = 8;
        for (int i = 0; i < found; ++i) {
            ldn_wire_send_line("LDN_ROOM %02x%02x%02x%02x%02x%02x ch=%d raw-advertisement=%s\n",
                               rooms[i].bssid[0], rooms[i].bssid[1], rooms[i].bssid[2],
                               rooms[i].bssid[3], rooms[i].bssid[4], rooms[i].bssid[5],
                               rooms[i].channel, rooms[i].iesHex);
        }
        ldn_wire_printf("LDN_SCAN_RESULT %d\n", found);
        return;
    }
    if (!strcmp(line, "LDN_PING")) {
        /* The firmware counts its UDP link frames here; a real session (M3) will feed them. */
        ldn_wire_printf("LDN_PONG %u %u %u\n", sPingTxAck, sPingRxAck, sPingRejected);
        return;
    }
    if (!strcmp(line, "LDN_ADAPTER host") || !strcmp(line, "LDN_ADAPTER uart")) {
        /* The GB-Link 'GB' byte stream (types 6/7) is wired already; the RFU1 role of the
         * bridge lands with the session (M3). */
        ldn_wire_printf("LDN_ADAPTER %s\n", line[12] == 'h' ? "host" : "uart");
        return;
    }
    if (!strcmp(line, "LDN_INFO")) {
        ldn_wire_printf("LDN_INFO frlg-ldn-bridge ldndroid chip=android transport=tcp\n");
        ldn_wire_printf("LDN_BOOT reset=power-on\n");
        return;
    }
    if (!strcmp(line, "LDN_BRIDGE_START")) {
        /* M3b: host the room on the phone's Wi-Fi (Switch joins). FRLG Direct Corner
         * identity by default; the session app_data refines it (M5). */
        ldn_room_config_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.communication_id = LDN_FRLG_COMM_ID;
        cfg.scene_id = LDN_FRLG_SCENE_ID;
        cfg.channel = 6;
        cfg.app_version = LDN_FRLG_APP_VERSION;
        cfg.maximum = LDN_FRLG_MAX_MEMBERS;
        cfg.host_name = "LDNDROID";
        /* the room must carry FRLG's Pia app data or the console cannot join it */
        ldn_frlg_room_t roomData;
        memset(&roomData, 0, sizeof(roomData));
        roomData.name = cfg.host_name;
        roomData.players = 1;
        roomData.language = 2;
        roomData.game_version = 3;
        roomData.nationally = 1;
        roomData.has_card = 1;
        roomData.trade_type = 1;
        static uint8_t appData[LDN_FRLG_APP_DATA_MAX];
        int appLen = ldn_frlg_app_data(appData, sizeof(appData), &roomData);
        if (appLen > 0) {
            cfg.app_data = appData;
            cfg.app_data_len = appLen;
        }
        int error = ldn_room_start(&cfg);
        if (error) {
            ldn_wire_printf("LDN_ERROR ROOM %s\n", strerror(-error));
        } else {
            /* from here the room's datagrams go through Pia: decrypted if they are a
             * console's session traffic, and the emulator gets W frames (kinds 6/7) */
            uint8_t ssid[16];
            ldn_room_ssid(ssid);
            if (ldn_pia_bridge_start(ssid, ldn_room_ip()) == 0) {
                ldn_wire_printf("LDN_PIA_STARTED host id=1\n");
            } else {
                ldn_wire_printf("LDN_PIA_ERROR start refused (room keeps raw UDP)\n");
            }
            ldn_wire_printf("LDN_BRIDGE_STARTED\n");
        }
        return;
    }
    if (!strncmp(line, "LDN_CONFIG ", 11)) {
        /* M5: host-room overrides (communication id, channel…). */
        ldn_wire_printf("LDN_ERROR NOT_IMPLEMENTED\n");
        return;
    }
    if (!strncmp(line, "LDN_UDP ", 8)) {
        /* The game's datagram for the room (kind-4 frames land here as text, like the
         * firmware's control link). The room sends it; errors report like the firmware. */
        char address[16];
        int used = 0;
        if (sscanf(line + 8, "%15s %n", address, &used) != 1) {
            ldn_wire_printf("LDN_UDP_ERROR %d\n", -EINVAL);
            return;
        }
        static uint8_t data[1472];
        size_t count = 0;
        const char *hex = line + 8 + used;
        int ok = (int) (strlen(hex) % 2 == 0);
        for (size_t i = 0; ok && i < strlen(hex) / 2; ++i) {
            char value[3] = {hex[2 * i], hex[2 * i + 1], 0};
            char *end = NULL;
            long byte = strtol(value, &end, 16);
            if (!end || *end) { ok = 0; break; }
            data[count++] = (uint8_t) byte;
        }
        if (!ok || !count || ldn_room_udp_out(address, data, count)) {
            ldn_wire_printf("LDN_UDP_ERROR %d\n", -EINVAL);
        }
        return;
    }
    if (!strcmp(line, "LDN_PIA_STATUS")) {
        char status[512];
        ldn_pia_bridge_status(status, sizeof(status));
        ldn_wire_printf("LDN_PIA_STATS %s\n", status);
        return;
    }
    if (!strcmp(line, "LDN_STOP")) {
        if (ldn_pia_bridge_running()) ldn_pia_bridge_stop();
        if (ldn_room_running()) ldn_room_stop();
        ldn_wire_printf("LDN_STOPPED\n");
        return;
    }
    if (!strcmp(line, "LDN_QUIET")) {
        ldn_wire_printf("LDN_QUIET_OK\n");
        return;
    }
    if (!strncmp(line, "LDN_KEY ", 8)) {
        handle_key(line);
        return;
    }
    if (!strcmp(line, "LDN_KEYS")) {
        bool kek, gen, master00, master12;
        ldnd_keys_status(&kek, &gen, &master00, &master12);
        /* ldndroid: protocol support stands in for the key ladder check of the firmware. */
        ldn_wire_printf("LDN_KEYS kek=%d gen=%d master00=%d master12=%d protocol1=%d protocol3=%d\n",
                        kek, gen, master00, master12, master00, master12);
        return;
    }
    if (!strcmp(line, "LDN_KEYS_ERASE")) {
        memset(sKeys, 0, sizeof(sKeys));
        ldn_wire_printf("LDN_KEYS_ERASED\n");
        return;
    }
    /* Unknown commands stay silent (the wire layer closes the request with LDN_DONE), exactly
     * like the firmware — never an LDN_ERROR, which the mGBA host treats as fatal. */
}
