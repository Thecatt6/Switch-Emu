/* Application data of an FRLG room hosted by us (Pia system header + room record).
 *
 * A Switch that joins our room reads this from the advertisement: without it the room
 * cannot be listed or joined by the game. Layout mirrors GB-Link's build_app_data()
 * (AGPL-3.0) — 92-byte Pia header, then the 24-byte room record as base-85 text. */
#ifndef LDNDROID_LDN_APPDATA_H
#define LDNDROID_LDN_APPDATA_H

#include <stddef.h>
#include <stdint.h>

#define LDN_FRLG_PIA_SYSTEM_VERSION 22
#define LDN_FRLG_GAME_VERSION 88
#define LDN_FRLG_APP_HEADER 92
#define LDN_FRLG_APP_RECORD 24
#define LDN_FRLG_APP_DATA_MAX (LDN_FRLG_APP_HEADER + LDN_FRLG_APP_RECORD / 4 * 5) /* 122 */

typedef struct {
    const char *name;      /* leader name shown in the room list */
    int players;           /* current participants (>=1) */
    int language;          /* gen-3 language code: 1 JP, 2 EN, 3 FR, 4 IT, 5 DE, 6 ES */
    int game_version;      /* gen-3 communication version word (bits 8-10) */
    int nationally;        /* 1: can link nationally (finished game / National Dex) */
    int has_card;          /* 1: trainer card available in the Union Room */
    int started;           /* 1: the activity has started */
    int trade_type;        /* 0-63 */
    int gender;            /* 0 male, 1 female */
    uint16_t trade_species;
    uint16_t trainer_id;
} ldn_frlg_room_t;

/* Builds the room application data. Returns its length, or -1 if it does not fit. */
int ldn_frlg_app_data(uint8_t *out, size_t cap, const ldn_frlg_room_t *room);

/* Decodes the room record back out (used by the self-test and by ad inspection).
 * Returns 24 on success, -1 if the buffer is not a room record. */
int ldn_frlg_read_record(const uint8_t *app, size_t length, uint8_t record[LDN_FRLG_APP_RECORD]);

#endif
