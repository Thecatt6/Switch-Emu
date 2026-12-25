/* Self-test of the FRLG room application data: structure, base-85 round trip, and the
 * fields a Switch reads back. Built and run by scripts/build-ldndroid.sh. */
#include <stdio.h>
#include <string.h>

#include "ldn_appdata.h"

static int failures;

static void check(int condition, const char *what)
{
    if (!condition) {
        printf("FAIL %s\n", what);
        ++failures;
    } else {
        printf("ok %s\n", what);
    }
}

int ldn_test_appdata(void)
{
    ldn_frlg_room_t room;
    memset(&room, 0, sizeof(room));
    room.name = "LDNDROID";
    room.players = 1;
    room.language = 2;      /* English */
    room.game_version = 3;
    room.nationally = 1;
    room.has_card = 1;
    room.trade_type = 1;
    room.trainer_id = 0x1234;
    room.trade_species = 25; /* Pikachu */

    uint8_t app[LDN_FRLG_APP_DATA_MAX];
    int n = ldn_frlg_app_data(app, sizeof(app), &room);
    check(n == LDN_FRLG_APP_DATA_MAX, "length is 92 + 30");
    check(n == 122, "122 bytes");
    check(app[0] == 0 && app[1] == 92, "header size big-endian 92");
    check(app[2] == 22, "pia system version 22");
    check(app[3] == 0 && app[4] == 88, "game version 88 big-endian");
    check(app[0x15] == 1, "player limit on");
    check(app[0x16] == 1, "one player");
    check(app[0x1b] == 1, "utf-8 flag");
    check(!memcmp(app + 0x1c, "LDNDROID", 8), "name stored at 0x1c");
    const char *banned = "\\";
    int clean = 1;
    for (int i = LDN_FRLG_APP_HEADER; i < n; ++i)
        if (app[i] < 0x23 || app[i] > 0x78 || app[i] == banned[0]) clean = 0;
    check(clean, "base-85 alphabet, no backslash");

    uint8_t rec[LDN_FRLG_APP_RECORD];
    check(ldn_frlg_read_record(app, (size_t) n, rec) == LDN_FRLG_APP_RECORD, "record decodes");
    check(rec[0] == 0x12 && rec[1] == 0x34, "trainer id round trip");
    /* gen-3 text: 'L' = 0xbb + 11, 'D' = 0xbb + 3 */
    check(rec[2] == 0xc6 && rec[3] == 0xbe, "name as gen-3 characters");
    /* a shorter name is padded with 0xff (8 bytes exactly: "LDNDROID" fills them) */
    room.name = "AB";
    ldn_frlg_app_data(app, sizeof(app), &room);
    ldn_frlg_read_record(app, LDN_FRLG_APP_DATA_MAX, rec);
    check(rec[2] == 0xbb && rec[3] == 0xbc && rec[4] == 0xff && rec[9] == 0xff,
          "name padded with 0xff");
    room.name = "LDNDROID";
    uint16_t word = (uint16_t)(rec[16] << 8 | rec[17]);
    check(((word >> 8) & 7) == 3, "game version bits");
    check(((word >> 11) & 7) == 2, "language bits");
    check((word & 3) == 1, "progress bits set");
    check(rec[18] == ((1 << 2) | 3), "trade type and national flag");
    check(rec[22] == 0 && rec[23] == 25, "trade species");

    /* a room whose name is longer than the header allows must be truncated, not overflow */
    char longName[200];
    memset(longName, 'A', sizeof(longName));
    longName[sizeof(longName) - 1] = 0;
    room.name = longName;
    n = ldn_frlg_app_data(app, sizeof(app), &room);
    check(n == LDN_FRLG_APP_DATA_MAX, "long name still fits");
    uint32_t stored = (uint32_t)app[0x17] << 24 | (uint32_t)app[0x18] << 16 |
                      (uint32_t)app[0x19] << 8 | app[0x1a];
    check(stored == LDN_FRLG_APP_HEADER - 0x1c, "name length clamped to the header");

    /* a buffer that is too small must be refused */
    uint8_t small[64];
    room.name = "X";
    check(ldn_frlg_app_data(small, sizeof(small), &room) == -1, "small buffer refused");
    check(ldn_frlg_read_record(small, sizeof(small), rec) == -1, "short buffer not a record");

    return failures;
}

#ifdef LDN_TEST_STANDALONE /* built as its own binary by scripts/build-ldndroid.sh */
int main(void)
{
    int failed = ldn_test_appdata();
    printf(failed ? "== FAILURES: %d ==\n" : "== ALL OK ==\n", failed);
    return failed ? 1 : 0;
}
#endif
