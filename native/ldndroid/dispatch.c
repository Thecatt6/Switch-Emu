/* ldndroid: LDN_* command dispatch. MPL-2.0 original code, responses kept byte-compatible
 * with GB-Link's ldn_control.c. */
#include "dispatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ldn_wire.h"

/* ldndroid: the firmware keeps keys in NVS; we keep them in memory for the daemon's lifetime
 * until the secure-storage milestone. Never logged, never returned. */
#define LDND_KEY_SLOTS 4
static const char *const kKeyNames[LDND_KEY_SLOTS] = {"kek", "gen", "master00", "master12"};
static uint8_t sKeys[LDND_KEY_SLOTS][16];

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
    if (!strncmp(line, "LDN_SCAN ", 9) || !strncmp(line, "LDN_CONFIG ", 11)) {
        /* Radio milestone: scan beacons (joiner) and start the AP + advertisement (host). */
        ldn_wire_printf("LDN_ERROR NOT_IMPLEMENTED\n");
        return;
    }
    if (!strcmp(line, "LDN_STOP")) {
        /* ldndroid: no radio session to stop yet; acknowledged so the host keeps going. */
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
    ldn_wire_printf("LDN_ERROR UNKNOWN_COMMAND\n");
}
