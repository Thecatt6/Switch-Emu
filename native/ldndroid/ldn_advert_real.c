/* Ground truth: a real advertisement captured from the air.
 *
 * FRLG room hosted by a console, captured on channel 11 from wifi-aware0 in monitor mode
 * (bssid 74:84:69:0d:fd:80, 280 bytes, GCM). It is the only sample we have of what a console
 * actually puts on the air, and it is worth keeping as a test: with a wrong key ladder our
 * encoder produced frames that decoded fine with our own decoder and that no console could
 * ever read. This module fails when the ladder regresses. Needs the console keys, so it is
 * skipped (not failed) when they are absent.
 */
#include "ldn_selftest.h"
#include "ldn_keys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char kRealAdvert[] =
    "7f0022aa040001010000000001006fa0233f80000000570f0000000052f12551a513c15df39c1e74ab8cfc6e04"
    "0300d4e1a29e994116f24f88127cc3edfe50bc41fdfcd25ff2bda6c360de3b5a38dca26a69b7891930e40879f7"
    "a5fd8defd306c7a1434a7609c76a095f421513518ede0af545b2e0b62c554b55e7b35338dddd0b41190e07bdab"
    "733ca40bc355893f8d6b436014bfd30e5b746196a3e948bbd437f2f00608386e1bc00fcfba594c4a7585d71eea"
    "602cc884423630c7a3d9286a9eacbc7de65bd8dec1c185d3c1680fa448debdb1cab0354a7a434b382f83525e68"
    "837ef84608ec6f678d0c15af3362e5e3848552569ace47b705228e697c9eba125d832e2797a3e36218801b6b1b"
    "088ab4ad0f31dfbc5ced";

static size_t decode_hex(uint8_t *out, size_t cap, const char *hex)
{
    size_t length = 0;
    for (size_t i = 0; hex[i] && hex[i + 1] && length < cap; i += 2) {
        char pair[3] = {hex[i], hex[i + 1], 0};
        char *end = NULL;
        long value = strtol(pair, &end, 16);
        if (!end || *end) break;
        out[length++] = (uint8_t) value;
    }
    return length;
}

static int contains(const char *haystack, const char *needle)
{
    return strstr(haystack, needle) != NULL;
}

int ldn_test_advert_real(void)
{
    int kek, gen, m00, m12;
    ldn_keys_status(&kek, &gen, &m00, &m12);
    if (!kek || !gen || !m12) {
        printf("advert-real: saltato, servono le chiavi della console (kek=%d gen=%d m12=%d)\n",
               kek, gen, m12);
        return 0;
    }
    static uint8_t body[512];
    size_t length = decode_hex(body, sizeof(body), kRealAdvert);
    int failed = 0;
    if (length != 280) {
        printf("advert-real: lunghezza %zu, attesa 280\n", length);
        ++failed;
    }
    unsigned long long commId = 0;
    for (int i = 0; i < 8; ++i) commId = (commId << 8) | body[12 + i];
    if (commId != 0x01006fa0233f8000ULL) {
        printf("advert-real: commid %016llx inatteso\n", commId);
        ++failed;
    }
    if (body[45] != 3) {
        printf("advert-real: formato %u, atteso 3 (GCM)\n", body[45]);
        ++failed;
    }
    static char report[4096];
    if (!ldn_advert_decode_report(body, length, report, sizeof(report))) {
        printf("advert-real: il decoder non riconosce il frame\n");
        return failed + 1;
    }
    if (!contains(report, "gcm: decifrato")) {
        printf("advert-real: decifratura fallita, la scala di chiavi e' sbagliata\n");
        ++failed;
    }
    if (!contains(report, "commid=01006fa0233f8000")) {
        printf("advert-real: commid non estratto dal report\n");
        ++failed;
    }
    if (!contains(report, "52f12551a513c15df39c1e74ab8cfc6e")) {
        printf("advert-real: ssid non estratto dal report\n");
        ++failed;
    }
    if (!failed) {
        printf("advert-real: advertisement reale decifrato (280 B, FRLG, GCM)\n");
        for (const char *line = report; *line;) {
            const char *end = strchr(line, '\n');
            size_t n = end ? (size_t) (end - line) : strlen(line);
            if (n && !strncmp(line, "room:", 5)) printf("advert-real: %.80s\n", line);
            line += n + (end ? 1 : 0);
            if (!end) break;
        }
    }
    return failed;
}
