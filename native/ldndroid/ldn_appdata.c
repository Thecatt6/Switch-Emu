#include "ldn_appdata.h"

#include <string.h>

/* Base-85 of the room record: 4-byte little-endian groups, 5 digits each, least
 * significant first, alphabet 0x23..0x78 skipping the backslash. Encoding the record is
 * the reverse of ldn_frlg_read_record() below. */
static uint8_t base85_digit(uint32_t value)
{
    uint8_t c = (uint8_t)(0x23 + value % 85);
    return c >= 0x5c ? (uint8_t)(c + 1) : c;
}

static void base85_encode(const uint8_t *in, size_t length, uint8_t *out)
{
    size_t n = 0;
    for (size_t i = 0; i + 4 <= length; i += 4) {
        uint32_t value = (uint32_t)in[i] | (uint32_t)in[i + 1] << 8 | (uint32_t)in[i + 2] << 16 |
                         (uint32_t)in[i + 3] << 24;
        for (int d = 0; d < 5; ++d, value /= 85) out[n++] = base85_digit(value);
    }
}

static uint32_t base85_value(uint8_t c)
{
    return c < 0x5c ? (uint32_t)(c - 0x23) : (uint32_t)(c - 0x24);
}

/* Gen-3 character set, uppercase/lowercase/digits only. Anything else becomes a space
 * so the name always stays readable. */
static uint8_t gen3_char(char c)
{
    if (c >= 'A' && c <= 'Z') return (uint8_t)(0xbb + (c - 'A'));
    if (c >= 'a' && c <= 'z') return (uint8_t)(0xd5 + (c - 'a'));
    if (c >= '0' && c <= '9') return (uint8_t)(0xa1 + (c - '0'));
    return 0;
}

int ldn_frlg_app_data(uint8_t *out, size_t cap, const ldn_frlg_room_t *room)
{
    if (!out || !room) return -1;
    if (cap < LDN_FRLG_APP_DATA_MAX) return -1;
    memset(out, 0, LDN_FRLG_APP_HEADER);

    /* Pia system header */
    out[0] = 0;                     /* header size 92, big-endian */
    out[1] = LDN_FRLG_APP_HEADER;
    out[2] = LDN_FRLG_PIA_SYSTEM_VERSION;
    out[3] = 0;                     /* game version 88, big-endian */
    out[4] = LDN_FRLG_GAME_VERSION;
    out[0x15] = 1;                  /* player limit on */
    out[0x16] = (uint8_t)(room->players > 0 ? room->players : 1);
    const char *name = room->name ? room->name : "LDNDROID";
    size_t nameLen = strlen(name);
    size_t room4 = LDN_FRLG_APP_HEADER - 0x1c; /* room left after the fixed fields */
    if (nameLen > room4) nameLen = room4;
    out[0x17] = (uint8_t)(nameLen >> 24);
    out[0x18] = (uint8_t)(nameLen >> 16);
    out[0x19] = (uint8_t)(nameLen >> 8);
    out[0x1a] = (uint8_t)nameLen;
    out[0x1b] = 1;                  /* UTF-8 */
    memcpy(out + 0x1c, name, nameLen);

    /* Room record, as a Switch's FRLG room carries it */
    uint8_t rec[LDN_FRLG_APP_RECORD];
    memset(rec, 0, sizeof(rec));
    rec[0] = (uint8_t)(room->trainer_id >> 8);
    rec[1] = (uint8_t)room->trainer_id;
    for (int i = 0; i < 8; ++i) rec[2 + i] = i < (int) nameLen ? gen3_char(name[i]) : 0xff;
    /* 10: adapter id (a real adapter's, 0 when hosted by us) */
    /* 12-15: partner info */
    uint16_t word = (uint16_t)((room->game_version & 7) << 8 | (room->language & 7) << 11 |
                               (room->has_card ? 0x4000 : 0) | (room->started ? 0x8000 : 0));
    word |= (uint16_t)(room->nationally ? 1 : 0); /* progress bits 0-1 */
    rec[16] = (uint8_t)(word >> 8);
    rec[17] = (uint8_t)word;
    rec[18] = (uint8_t)(((room->trade_type & 0x3f) << 2) | (room->nationally ? 3 : 0));
    rec[19] = (uint8_t)((room->gender ? 0x80 : 0));
    rec[22] = (uint8_t)(room->trade_species >> 8);
    rec[23] = (uint8_t)room->trade_species;
    base85_encode(rec, sizeof(rec), out + LDN_FRLG_APP_HEADER);
    return LDN_FRLG_APP_DATA_MAX;
}

int ldn_frlg_read_record(const uint8_t *app, size_t length, uint8_t record[LDN_FRLG_APP_RECORD])
{
    if (!app || !record) return -1;
    if (length < LDN_FRLG_APP_DATA_MAX) return -1;
    if (((app[0] << 8) | app[1]) != LDN_FRLG_APP_HEADER) return -1;
    const uint8_t *text = app + LDN_FRLG_APP_HEADER;
    for (int group = 0; group < LDN_FRLG_APP_RECORD / 4; ++group) {
        uint32_t value = 0;
        for (int d = 4; d >= 0; --d) {
            uint8_t c = text[group * 5 + (size_t) d];
            if (c < 0x23 || c == 0x5c || c > 0x78) return -1;
            value = value * 85 + base85_value(c);
        }
        record[group * 4 + 0] = (uint8_t)value;
        record[group * 4 + 1] = (uint8_t)(value >> 8);
        record[group * 4 + 2] = (uint8_t)(value >> 16);
        record[group * 4 + 3] = (uint8_t)(value >> 24);
    }
    return LDN_FRLG_APP_RECORD;
}
