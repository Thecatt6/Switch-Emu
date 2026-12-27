#include "ldn_selftest.h"

#include <stdio.h>
#include <string.h>

#include "ldn_pia_crypto.h"

static const ldn_selftest_module kModules[] = {
    {"crypto-ladder", "key ladder, advertisement, auth request/response", ldn_test_keys},
    {"appdata", "FRLG room application data (Pia header + base-85 record)", ldn_test_appdata},
    {"pia-crypto", "Pia datagram envelope, CRC32, zstd raw block + decoder", ldn_test_pia_crypto},
    {"pia-modules", "Pia messages, W frames and the tolerant session (cross-tested)", ldn_test_pia_modules},
    {"pia-bridge", "bridge: room datagrams <-> Pia session <-> W frames", ldn_test_pia_bridge},
    {"advert-real", "advertisement captured from a real FRLG room (needs console keys)",
     ldn_test_advert_real},
};

const ldn_selftest_module *ldn_selftest_modules(int *count)
{
    if (count) *count = (int)(sizeof(kModules) / sizeof(kModules[0]));
    return kModules;
}

int ldn_selftest_run(const char *name)
{
    int count = 0;
    const ldn_selftest_module *modules = ldn_selftest_modules(&count);
    int runAll = !name || !strcmp(name, "all");
    int total = 0, ran = 0;
    for (int i = 0; i < count; ++i) {
        if (!runAll && strcmp(name, modules[i].name)) continue;
        printf("== module %s: %s ==\n", modules[i].name, modules[i].description);
        fflush(stdout);
        int failed = modules[i].run();
        printf("== module %s: %s ==\n", modules[i].name, failed ? "FAIL" : "PASS");
        fflush(stdout);
        total += failed;
        ++ran;
    }
    if (!ran) {
        printf("modulo sconosciuto: %s. Disponibili:", name);
        for (int i = 0; i < count; ++i) printf(" %s", modules[i].name);
        printf(" all\n");
        return -1;
    }
    if (!ldn_pia_decompress_available())
        printf("nota: contesto zstd non allocato, decodificano solo i frame non compressi\n");
    printf("== selftest: %s (%d controlli falliti) ==\n", total ? "FAIL" : "PASS", total);
    return total;
}
