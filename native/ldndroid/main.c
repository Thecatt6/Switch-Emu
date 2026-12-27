/* ldndroid: entry point. MPL-2.0 original code.
 *
 *   ldndroid probe                radio/system capability report (also useful on a PC)
 *   ldndroid serve [--port N]     the GB-Link serial protocol over TCP loopback for the app
 *   ldndroid host                 host the room standalone (test path, prints events)
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "dispatch.h"
#include "ldn_keys.h"
#include "ldn_appdata.h"
#include "ldn_selftest.h"
#include "ldn_pia_bridge.h"
#include "ldn_room.h"
#include "ldn_wire.h"
#include "transport.h"
#include "wifi.h"
#include "wifi_probe.h"

#define DEFAULT_PORT 54242

/* Serve mode: room events reach the game as wire events; datagrams as kind-5 frames. */
static void room_event_to_wire(const char *line) { ldn_wire_send_line("%s", line); }

static void room_udp_to_wire(const uint8_t ip[4], const uint8_t *data, size_t len)
{
    ldn_wire_send_udp(ip, data, len);
}

static volatile sig_atomic_t g_hostStop;

static void on_host_signal(int signalNumber)
{
    (void) signalNumber;
    g_hostStop = 1;
}

/* Where the keys can be: the reduced file first, then a full prod.keys dump (the loader
 * accepts both). Guessing here saves a wasted attempt with random keys, which the console
 * always refuses. */
static const char *kKeyCandidates[] = {
    "/data/local/tmp/ldn.keys",
    "/data/local/tmp/prod.keys",
    "/sdcard/prod.keys",
    "/sdcard/switch/prod.keys",
};

static const char *find_keys(const char *explicitPath, int *loaded)
{
    *loaded = 0;
    if (explicitPath) {
        if (access(explicitPath, R_OK) == 0 && ldn_room_load_keys_file(explicitPath) == 0) {
            *loaded = 1;
        }
        return explicitPath;
    }
    for (size_t i = 0; i < sizeof(kKeyCandidates) / sizeof(kKeyCandidates[0]); ++i) {
        if (access(kKeyCandidates[i], R_OK) == 0 &&
            ldn_room_load_keys_file(kKeyCandidates[i]) == 0) {
            *loaded = 1;
            return kKeyCandidates[i];
        }
    }
    return kKeyCandidates[0];
}

/* `ldndroid keys [--keys FILE]`: which keys were recognised, never their values. */
static int keys_report(int argc, char **argv)
{
    const char *explicitPath = NULL;
    int loaded = 0, kek, gen, m00, m12;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--keys") && i + 1 < argc) explicitPath = argv[++i];
    }
    const char *path = find_keys(explicitPath, &loaded);
    ldn_keys_status(&kek, &gen, &m00, &m12);
    printf("file:   %s (%s)\n", path, loaded ? "letto" : "NON leggibile");
    printf("chiavi: kek=%d gen=%d master00=%d master12=%d\n", kek, gen, m00, m12);
    if (kek && gen && m12) {
        printf("esito:  OK — la stanza puo' usare le chiavi vere\n");
        return 0;
    }
    printf("esito:  MANCANO — senza queste la stanza parte con chiavi casuali e la Switch\n"
           "        la rifiuta. Servono aes_kek_generation_source, aes_key_generation_source\n"
           "        e master_key_12 (master_key_00 e' opzionale).\n");
    if (!loaded) {
        printf("        Il file non esiste o non e' leggibile: controlla il percorso con\n"
               "        ./ldndroid keys --keys /percorso/prod.keys\n");
    } else if (kek || gen || m12) {
        printf("        Il file e' leggibile e alcune chiavi ci sono: mancano quelle segnate 0.\n"
               "        Servono tutte e tre (kek, gen, master12) per far entrare la Switch.\n");
    } else {
        printf("        Il file e' leggibile ma nessun nome e' riconosciuto: servono righe tipo\n"
               "        aes_kek_generation_source = 00112233...  (minuscolo o maiuscolo, va bene)\n"
               "        oppure la forma ridotta  kek=00112233...  gen=...  master12=...\n");
    }
    return 1;
}

static int host_standalone(int argc, char **argv)
{
    int channel = 6, visible = 0, pia = 1, advType = 3, addr3Broadcast = 0;
    int dumpAdv = 0, advProbe = 0, advTxMonitor = 0, advTxVendor = 0, advSelfcheck = 0;
    uint64_t commId = LDN_FRLG_COMM_ID;
    int sceneId = LDN_FRLG_SCENE_ID, ldnVersion = 0;
    const char *name = "LDNDROID", *keysArg = NULL;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--visible")) visible = 1; /* flag, no value */
        else if (!strcmp(argv[i], "--no-pia")) pia = 0; /* flag, no value */
        else if (!strcmp(argv[i], "--channel") && i + 1 < argc) channel = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--name") && i + 1 < argc) name = argv[++i];
        else if (!strcmp(argv[i], "--keys") && i + 1 < argc) keysArg = argv[++i];
        else if (!strcmp(argv[i], "--adv") && i + 1 < argc) {
            /* which encryption type the advertisement declares: gcm (default) or plain */
            const char *type = argv[++i];
            advType = !strcmp(type, "plain") ? 1 : !strcmp(type, "gcm") ? 3 : 0;
            if (!advType) {
                fprintf(stderr, "ldndroid host: --adv vuole 'gcm' o 'plain'\n");
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--addr3") && i + 1 < argc) {
            const char *mode = argv[++i];
            addr3Broadcast = !strcmp(mode, "bc") ? 1 : !strcmp(mode, "ap") ? 0 : -1;
            if (addr3Broadcast < 0) {
                fprintf(stderr, "ldndroid host: --addr3 vuole 'ap' (BSSID) o 'bc' (broadcast)\n");
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--ldn-version") && i + 1 < argc) ldnVersion = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--adv-tx") && i + 1 < argc) {
            const char *path = argv[++i];
            advTxMonitor = !strcmp(path, "monitor") ? 1 : 0;
            advTxVendor = !strcmp(path, "vendor") ? 1 : 0;
            if (strcmp(path, "monitor") && strcmp(path, "vendor") && strcmp(path, "nl80211")) {
                fprintf(stderr, "ldndroid host: --adv-tx vuole 'nl80211', 'monitor' o 'vendor'\n");
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--dump-adv")) dumpAdv = 1; /* flag, no value */
        else if (!strcmp(argv[i], "--adv-probe")) advProbe = 1; /* flag, no value */
        else if (!strcmp(argv[i], "--adv-selfcheck")) advSelfcheck = 1; /* flag, no value */
        else if (!strcmp(argv[i], "--adv-iface") && i + 1 < argc) {
            /* which netdev carries the action frame: wlan0 (the SAP) or a device like p2p0.
             * The driver's mgmt_tx is in the P2P module, so the interface may matter. */
            wifi_set_tx_iface(argv[++i]);
            if (strcmp(wifi_tx_iface(), "wlan0")) {
                /* a P2P device ships down: cfg80211 would answer ENETDOWN for every frame.
                 * It is also kept out of reach of the sniffer, which would otherwise retype the
                 * very interface we are transmitting from and end the test before it starts. */
                int type = -1;
                if (!wifi_iface_type(wifi_tx_iface(), &type) && type == 6) {
                    /* a monitor netdev cannot transmit management frames at all: cfg80211
                     * answers ENETDOWN for every frame, so the test would prove nothing */
                    fprintf(stderr,
                            "ldndroid host: %s e' in modalita' monitor e qcacld non la riporta\n"
                            "  indietro: ./ldndroid iface %s wifi-cycle   (poi riprova)\n",
                            wifi_tx_iface(), wifi_tx_iface());
                    return 2;
                }
                int up = wifi_iface_up(wifi_tx_iface());
                wifi_protect_interface(wifi_tx_iface());
                if (up) {
                    fprintf(stderr, "ldndroid host: non riesco ad alzare %s (%s)\n",
                            wifi_tx_iface(), strerror(-up));
                    return 2;
                }
                fprintf(stderr, "ldndroid host: advertisement inviato da %s (alzata ora), "
                                "cattura su un'altra interfaccia\n", wifi_tx_iface());
            }
        }
        else if (!strcmp(argv[i], "--scene") && i + 1 < argc) sceneId = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--commid") && i + 1 < argc) commId = strtoull(argv[++i], NULL, 16);
    }
    int keysLoaded = 0;
    const char *keysPath = find_keys(keysArg, &keysLoaded);
    int kek, gen, m00, m12;
    ldn_keys_status(&kek, &gen, &m00, &m12);
    if (!kek || !gen || !m12) {
        fprintf(stderr,
                "ldndroid host: chiavi LDN assenti (kek=%d gen=%d master12=%d) — parto con\n"
                "  chiavi casuali di test (la Switch rifiutera' la stanza).\n"
                "  Provato: %s. Diagnosi senza avviare la stanza: ./ldndroid keys\n",
                kek, gen, m12, keysPath);
    } else {
        fprintf(stderr, "ldndroid host: chiavi da %s (kek=%d gen=%d master12=%d)\n", keysPath,
                kek, gen, m12);
    }
    signal(SIGPIPE, SIG_IGN);
    ldn_room_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.communication_id = commId;
    cfg.scene_id = (uint16_t) sceneId;
    cfg.adv_type = advType;
    cfg.addr3_broadcast = addr3Broadcast;
    cfg.ldn_version = ldnVersion;
    cfg.adv_tx_monitor = advTxMonitor;
    cfg.adv_tx_vendor = advTxVendor;
    cfg.channel = channel;
    cfg.app_version = LDN_FRLG_APP_VERSION;
    cfg.maximum = LDN_FRLG_MAX_MEMBERS;
    cfg.host_name = name;
    cfg.visible = visible;
    /* a joining Switch reads FRLG's Pia app data from the advertisement: without it the
     * game cannot list or join the room */
    ldn_frlg_room_t roomData;
    memset(&roomData, 0, sizeof(roomData));
    roomData.name = name;
    roomData.players = 1;
    roomData.language = 2;    /* English */
    roomData.game_version = 3;
    roomData.nationally = 1;
    roomData.has_card = 1;
    roomData.trade_type = 1;
    roomData.trainer_id = (uint16_t)(cfg.communication_id & 0xffff);
    static uint8_t appData[LDN_FRLG_APP_DATA_MAX];
    int appLen = ldn_frlg_app_data(appData, sizeof(appData), &roomData);
    if (appLen > 0) {
        cfg.app_data = appData;
        cfg.app_data_len = appLen;
        fprintf(stderr, "ldndroid: app data FRLG %d bytes (leader \"%s\")\n", appLen, name);
    }
    int error = ldn_room_start(&cfg);
    if (error) {
        fprintf(stderr, "ldndroid host: stanza non avviata (%s)\n", strerror(-error));
        return 1;
    }
    /* Pia bridge: decrypts what the consoles send and answers them. Off only with --no-pia. */
    if (pia) {
        uint8_t ssid[16];
        ldn_room_ssid(ssid);
        if (ldn_pia_bridge_start(ssid, ldn_room_ip()) == 0) {
            fprintf(stderr, "ldndroid: bridge Pia attivo (decifra e risponde alle console)\n");
        } else {
            fprintf(stderr, "ldndroid: bridge Pia non avviato (vedi sopra); la stanza resta su\n");
        }
    }
    /* Diagnostics for "the room is on the air but the game does not list it": dump the exact
     * action frame, then check whether the driver really transmits what it accepted. */
    if (dumpAdv) {
        static uint8_t frame[24 + 1536];
        size_t length = ldn_room_adv_frame(frame, sizeof(frame));
        if (length) {
            fprintf(stderr, "ldndroid: advertisement %zu byte (frame completo):\n  ",
                    length);
            for (size_t i = 0; i < length; ++i) {
                fprintf(stderr, "%02x", frame[i]);
                if ((i + 1) % 32 == 0) fprintf(stderr, "\n  ");
            }
            fprintf(stderr, "\n");
        } else {
            fprintf(stderr, "ldndroid: nessun advertisement da mostrare\n");
        }
    }
    if (advSelfcheck) {
        /* one command, one answer: the room keeps transmitting and we listen to ourselves on
         * the same monitor interface, so nothing can be misread as "nothing happened" */
        int seen;
        fprintf(stderr, "ldndroid: auto-verifica, 12 s di ascolto delle nostre trasmissioni...\n");
        sleep(4);
        /* with monitor TX the capture interface already exists and is on our channel; with the
         * other two paths there is no monitor interface, so set one up for the check alone */
        /* channel 0 = stay on the AP's channel: retuning a monitor interface costs the radio
         * (the driver answers EBUSY and the fallback downs wlan0, i.e. our own room) */
        seen = advTxMonitor ? wifi_sniff_own_adv(12) : wifi_sniff_adv(12, 0);
        if (seen < 0) {
            fprintf(stderr,
                    "LDN_ROOM adv-selfcheck: non ho potuto aprire un'interfaccia di cattura (%s)\n",
                    strerror(-seen));
        } else {
            fprintf(stderr, "LDN_ROOM adv-selfcheck: %d advertisement nostri in onda %s\n", seen,
                    seen > 0 ? "=> LA TRASMISSIONE FUNZIONA"
                             : "=> i frame non escono (vedi le righe sniff sopra)");
        }
    }
    if (advProbe) {
        unsigned delta = 0;
        int error;
        fprintf(stderr, "ldndroid: sonda di trasmissione, 3 s...\n");
        sleep(3);
        error = ldn_room_adv_probe(200, &delta);
        fprintf(stderr,
                "LDN_ROOM adv-probe: 200 frame inviati, driver=%s, tx_packets +%u %s\n",
                error ? strerror(-error) : "accettati", delta,
                delta >= 150 ? "(i frame PARTONO)" : "(il driver li sta scartando in silenzio)");
        if (delta < 150)
            fprintf(stderr,
                    "  In questo caso l'advertisement non arriva mai alla console: non e' un\n"
                    "  problema di formato ma di trasmissione (nl80211 su questa interfaccia).\n");
    }
    fprintf(stderr,
            "ldndroid: stanza attiva (ch %d, %s). SSID esadecimale %s. Ctrl+C per fermare\n"
            "  (ferma anche hostapd: niente processi orfani che occupano wlan0).\n",
            channel, ldn_room_ip(), visible ? "VISIBILE" : "nascosto");
    /* without this, Ctrl+C killed the daemon leaving hostapd orphaned on wlan0 with
     * the old config — the room then "disappeared" for every later run */
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_host_signal;
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    while (!g_hostStop) pause();
    ldn_pia_bridge_stop();
    ldn_room_stop();
    fprintf(stderr, "ldndroid: stanza fermata.\n");
    return 0;
}

static int serve(int port)
{
    signal(SIGPIPE, SIG_IGN);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        perror("socket");
        return 1;
    }
    int one = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons((unsigned short) port);
    if (bind(listener, (struct sockaddr *) &address, sizeof(address)) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(listener, 1) < 0) {
        perror("listen");
        return 1;
    }
    fprintf(stderr, "ldndroid: in ascolto su 127.0.0.1:%d (in attesa dell'app)\n", port);
    for (;;) {
        int client = accept(listener, NULL, NULL);
        if (client < 0) continue;
        ldnd_transport_set(client);
        /* The firmware greets a new host connection with the hello frame; the app counts on
         * it after opening the link. */
        ldn_wire_enable();
        ldn_room_set_event(room_event_to_wire);
        /* with the Pia bridge running the room's datagrams belong to it */
        if (ldn_pia_bridge_running()) ldn_pia_bridge_attach();
        else ldn_room_set_udp_in(room_udp_to_wire);
        static uint8_t buffer[4096];
        ssize_t got;
        while ((got = read(client, buffer, sizeof(buffer))) > 0) {
            for (ssize_t i = 0; i < got; ++i) {
                ldn_wire_feed(buffer[i], ldnd_dispatch);
            }
        }
        ldnd_transport_set(-1);
        close(client);
        if (ldn_pia_bridge_running()) ldn_pia_bridge_stop();
        fprintf(stderr, "ldndroid: app disconnessa\n");
    }
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "probe")) {
        return wifi_probe_report();
    }
    if (argc >= 2 && !strcmp(argv[1], "aptest")) {
        return wifi_ap_test(12);
    }
    if (argc >= 2 && !strcmp(argv[1], "selftest")) {
        /* one module at a time, on the phone: no console and no other module needed.
         * The modules that touch the real protocol need the console keys: load them here, the
         * same way host and decode do, or every such module silently reports "skipped". */
        int loaded = 0;
        const char *path = find_keys(NULL, &loaded);
        if (loaded) fprintf(stderr, "ldndroid selftest: chiavi da %s\n", path);
        else fprintf(stderr, "ldndroid selftest: chiavi non caricate (%s)\n", path);
        int failed = ldn_selftest_run(argc > 2 ? argv[2] : "all");
        return failed < 0 ? 2 : failed == 0 ? 0 : 1;
    }
    if (argc >= 2 && !strcmp(argv[1], "decode")) {
        /* decode what `scan` printed: needs the room keys to read an AES-GCM advertisement */
        static char input[8192];
        size_t got = 0;
        if (argc > 2) {
            size_t n = strlen(argv[2]);
            if (n >= sizeof(input)) n = sizeof(input) - 1;
            memcpy(input, argv[2], n);
            got = n;
        } else {
            got = fread(input, 1, sizeof(input) - 1, stdin);
        }
        input[got] = 0;
        static uint8_t body[4096];
        size_t length = 0;
        for (size_t i = 0; i + 1 < got && length < sizeof(body);) {
            if (input[i] == ' ' || input[i] == '\n' || input[i] == '\r') { ++i; continue; }
            char pair[3] = {input[i], input[i + 1], 0};
            char *end = NULL;
            long value = strtol(pair, &end, 16);
            if (!end || *end) break;
            body[length++] = (uint8_t) value;
            i += 2;
        }
        if (length < 68) {
            fprintf(stderr, "ldndroid decode: servono almeno 68 byte di advertisement (hex)\n");
            return 2;
        }
        int loaded = 0;
        const char *keysPath = find_keys(NULL, &loaded);
        if (!loaded) {
            /* the advertisement key is derived from the console's keys: without them nothing can
             * be decrypted, and calling that "bad signature" sent us looking in the wrong place */
            fprintf(stderr, "ldndroid decode: chiavi non caricate (%s) — la chiave "
                            "dell'advertisement deriva da quelle della console\n", keysPath);
            return 2;
        }
        static char report[8192];
        if (!ldn_advert_decode_report(body, length, report, sizeof(report))) {
            fprintf(stderr, "ldndroid decode: non e' un advertisement LDN (firma assente)\n");
            return 1;
        }
        printf("%s", report);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "netpass")) { /* netpass <body-hex> [bssid] */
        /* What a client needs to associate to a console's LDN room: the SSID is the hex of the
         * 16 network id bytes, the Wi-Fi key is the session data key. Printed for the operator's
         * own room, so it can be tried with the phone's own Wi-Fi: no supplicant of ours. */
        int loaded = 0;
        const char *path = find_keys(NULL, &loaded);
        if (!loaded) {
            fprintf(stderr, "ldndroid netpass: chiavi non caricate (%s)\n", path);
            return 2;
        }
        static uint8_t body[4096];
        size_t length = 0;
        size_t n = strlen(argv[2]);
        for (size_t i = 0; i + 1 < n && length < sizeof(body); i += 2) {
            char pair[3] = {argv[2][i], argv[2][i + 1], 0};
            char *end = NULL;
            long value = strtol(pair, &end, 16);
            if (!end || *end) break;
            body[length++] = (uint8_t) value;
        }
        static uint8_t plain[2048];
        size_t size = ldn_advert_plain(body, length, plain, sizeof(plain));
        if (!size) {
            fprintf(stderr, "ldndroid netpass: advertisement non leggibile con queste chiavi\n");
            return 1;
        }
        static const uint8_t zeros[16] = {0};
        static const uint8_t seed[64] = {
            0xfc, 0xb6, 0xf6, 0xad, 0xb9, 0xdf, 0xea, 0x66, 0xac, 0xa9, 0xc3, 0x26, 0x14, 0x9d,
            0x2b, 0x3b, 0x08, 0xa7, 0x81, 0x89, 0x5c, 0xbf, 0x78, 0xf7, 0x20, 0xd7, 0x8b, 0x85,
            0xa5, 0x75, 0x84, 0xa9, 0x96, 0x65, 0xd2, 0x37, 0x79, 0x7b, 0x2a, 0x41, 0xdd, 0xef,
            0x14, 0x06, 0x3e, 0xc2, 0x8d, 0x25, 0x91, 0x43, 0xaf, 0x78, 0x32, 0xfb, 0x3c, 0xbc,
            0xf2, 0x75, 0x9c, 0xbf, 0xbd, 0xc8, 0x1d, 0x8c};
        char ssid[33];
        for (int i = 0; i < 16; ++i) snprintf(ssid + 2 * i, 3, "%02x", body[28 + i]);
        /* layout of the decrypted payload: server random 16, token 8, security, policy,
         * app version 2, unknown 8, channel 2, max, count (as in kinnay/LDN) */
        unsigned channelWord = (unsigned) (plain[36] << 8) | plain[37];
        printf("netpass: ssid=%s ch=%u banda=%u sicurezza=%u policy=%u max=%u membri=%u\n",
               ssid, channelWord & 0x3ff, channelWord >> 10, plain[24], plain[25], plain[38],
               plain[39]);
        printf("netpass: candidati per la chiave Wi-Fi (prova in ordine):\n");
        const struct { const char *label; const uint8_t *data; size_t len; } candidates[] = {
            {"password = 16 byte nulli", zeros, 16},
            {"password = 64 byte (seme GB-Link)", seed, 64},
            {"password = vuota", NULL, 0},
        };
        /* the BSSID is not inside the advertisement payload: it is the transmitter address of
         * the 802.11 header, which `scan` prints as bssid=. Passing a made-up one (-b) makes
         * Android wait forever for an access point that does not exist. */
        const char *bssid = argc > 3 ? argv[3] : NULL;
        for (unsigned i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
            uint8_t key[16];
            if (!ldn_keys_data_key(plain, candidates[i].data, candidates[i].len, 3, key)) continue;
            char passphrase[33];
            for (int k = 0; k < 16; ++k) snprintf(passphrase + 2 * k, 3, "%02x", key[k]);
            printf("netpass: %s\n", candidates[i].label);
            /* -h marks the network hidden: the console's access point does not broadcast its
             * SSID (its beacon carries zeroes), and without -h Android never even tries.
             * -b pins the BSSID and -r none keeps our MAC stable, so we can recognise ourselves
             * in the room's participant list afterwards. */
            printf("  cmd wifi connect-network %s wpa2 %s -h%s%s -r none\n", ssid, passphrase,
                   bssid ? " -b " : "", bssid ? bssid : "");
            memset(key, 0, sizeof(key));
            memset(passphrase, 0, sizeof(passphrase));
        }
        printf("netpass: se fallisce, l'SSID e la passphrase cambiano a ogni nuova stanza: "
               "rigenerali con una cattura fresca\n");
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "iface")) {
        /* inspect or restore a netdev type: an interface left in monitor mode rejects every
         * management frame with ENETDOWN, and only a retype while down fixes it */
        int type = -1;
        int error = wifi_iface_type(argv[2], &type);
        printf("iface: %s tipo=%d (%s)%s\n", argv[2], type, wifi_iface_type_name(type),
               error ? "" : "");
        if (argc < 4) return error ? 1 : 0;
        if (!strcmp(argv[3], "wifi-cycle")) {
            /* qcacld turns a netdev into monitor but refuses the way back (EOPNOTSUPP on
             * SET_INTERFACE), so the only clean restore is letting the framework rebuild it */
            printf("iface: ciclo del Wi-Fi per ricreare %s…\n", argv[2]);
            system("svc wifi disable");
            sleep(4);
            system("svc wifi enable");
            sleep(8);
            error = wifi_iface_type(argv[2], &type);
            printf("iface: %s dopo il ciclo tipo=%d (%s)%s\n", argv[2], type,
                   wifi_iface_type_name(type), error ? strerror(-error) : "");
            return error ? 1 : 0;
        }
        /* SET_INTERFACE towards the type the netdev already has is answered with EINVAL, which
         * looked like a failure while it meant "nothing to do": say that instead */
        int wanted = wifi_iface_type_from_name(argv[3]);
        int current = -1;
        if (!wifi_iface_type(argv[2], &current) && current == wanted) {
            printf("iface: %s è già tipo %d (%s), niente da fare\n", argv[2], current,
                   wifi_iface_type_name(current));
            return 0;
        }
        int changed = wifi_set_iface_type_name(argv[2], argv[3]);
        if (changed) {
            printf("iface: cambio a %s rifiutato (%s)\n", argv[3], strerror(-changed));
            return 1;
        }
        error = wifi_iface_type(argv[2], &type);
        printf("iface: %s ora tipo=%d (%s)\n", argv[2], type, wifi_iface_type_name(type));
        return 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "assoc")) {
        /* assoc <bssid> <ssid> <passphrase> [ifname] [--seconds N]
         * the BSSID comes from `scan` (transmitter of the advertisement), the SSID and the
         * passphrase from `netpass`: this is the same association Android refuses to attempt on
         * a hidden AP, done through nl80211 instead of the network selection. */
        uint8_t mac[6];
        if (sscanf(argv[2], "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &mac[0], &mac[1], &mac[2], &mac[3],
                   &mac[4], &mac[5]) != 6) {
            printf("assoc: bssid non valido, atteso aa:bb:cc:dd:ee:ff\n");
            return 1;
        }
        const char *ifname = argc > 5 && argv[5][0] != '-' ? argv[5] : "wlan0";
        int seconds = 8;
        unsigned freqHint = 0;
        for (int i = 5; i < argc; ++i) {
            if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atoi(argv[i + 1]);
            /* --channel skips the scan: the room's channel comes from the advertisement, and a
             * scan is refused with EBUSY while another process holds the radio */
            if (!strcmp(argv[i], "--channel") && i + 1 < argc) {
                int channel = atoi(argv[i + 1]);
                if (channel == 14) freqHint = 2484;
                else if (channel >= 1 && channel <= 13) freqHint = 2412 + 5 * (unsigned) (channel - 1);
            }
            if (!strcmp(argv[i], "--freq") && i + 1 < argc) freqHint = (unsigned) atoi(argv[i + 1]);
        }
        /* a passphrase of "-" asks for the association alone and then watches for EAPOL, which
         * tells us whether the 4-way can be run from here */
        const char *passphrase = strcmp(argv[4], "-") ? argv[4] : "";
        int result = wifi_assoc(ifname, mac, argv[3], passphrase, seconds, freqHint);
        if (!result && !*passphrase) wifi_eapol_watch(ifname, 8);
        if (!result)
            printf("assoc: ora serve un indirizzo: ip addr add 169.254.15.2/16 dev %s && "
                   "ping -c 2 169.254.15.1\n", ifname);
        return result ? 1 : 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "join")) {
        /* join <bssid> <ssid> <data-key-hex> [ifname] [--channel C] [--seconds N]
         * The room has no authenticator: it is joined with the LDN data key installed as a CCMP
         * key, and the LDN frames themselves travel on the control port (0x88b7). */
        uint8_t mac[6], key[16];
        if (sscanf(argv[2], "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &mac[0], &mac[1], &mac[2], &mac[3],
                   &mac[4], &mac[5]) != 6) {
            printf("join: bssid non valido, atteso aa:bb:cc:dd:ee:ff\n");
            return 1;
        }
        if (strlen(argv[4]) != 32) {
            printf("join: il data key sono 32 caratteri hex (16 byte, come li stampa netpass)\n");
            return 1;
        }
        for (int i = 0; i < 16; ++i) {
            unsigned value = 0;
            if (sscanf(argv[4] + 2 * i, "%2x", &value) != 1) {
                printf("join: data key non esadecimale\n");
                return 1;
            }
            key[i] = (uint8_t) value;
        }
        const char *ifname = argc > 5 && argv[5][0] != '-' ? argv[5] : "wlan0";
        unsigned freq = 0;
        int seconds = 12, plain = 0;
        uint8_t pmkStorage[32];
        const uint8_t *pmk = NULL;
        for (int i = 5; i < argc; ++i) {
            if (!strcmp(argv[i], "--plain")) plain = 1;
            if (!strcmp(argv[i], "--eapol") && i + 1 < argc) {
                /* give the firmware a PMK and claim EAPOL: if the room answers with a 1/4 it has
                 * an authenticator, if it stays silent it does not (the reference hooks it away) */
                if (strlen(argv[i + 1]) != 64) {
                    printf("join: --eapol vuole una PMK di 64 caratteri hex (32 byte)\n");
                    return 1;
                }
                for (int b = 0; b < 32; ++b) {
                    unsigned value = 0;
                    if (sscanf(argv[i + 1] + 2 * b, "%2x", &value) != 1) {
                        printf("join: PMK non esadecimale\n");
                        return 1;
                    }
                    pmkStorage[b] = (uint8_t) value;
                }
                pmk = pmkStorage;
            }
            if (!strcmp(argv[i], "--channel") && i + 1 < argc) {
                int channel = atoi(argv[i + 1]);
                if (channel >= 1 && channel <= 13) freq = 2412 + 5 * (unsigned) (channel - 1);
            }
            if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atoi(argv[i + 1]);
        }
        return wifi_join(ifname, mac, argv[3], key, freq, seconds, plain, pmk) ? 1 : 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "drvcmd")) {
        /* transport probe: is qcacld's driver-command ioctl reachable at all, and what does it
         * answer for a given command? "drvcmd wlan0 GETBAND" is the cheapest sanity check. */
        const char *iface = argv[2];
        size_t length = 0;
        static char command[4096];
        int sweep = 0;
        for (int i = 3; i < argc; ++i) {
            if (!strcmp(argv[i], "--sweep")) { sweep = 1; continue; }
            size_t n = strlen(argv[i]);
            if (length + n + 2 >= sizeof(command)) break;
            if (length) command[length++] = ' ';
            memcpy(command + length, argv[i], n);
            length += n;
        }
        static char reply[4096];
        int used = 0;
        int error;
        if (sweep) {
            /* every number the kernel routes to ndo_do_ioctl: if all of them answer -95 the
             * netdev has no ndo_do_ioctl at all and no command could ever get through */
            for (int offset = 0; offset <= 15; ++offset) {
                char probe[4096];
                int probeUsed = 0;
                int result = wifi_drv_command_ex(iface, command, length, probe, sizeof(probe),
                                                 &probeUsed, SIOCDEVPRIVATE + offset);
                printf("drvcmd: 0x%04x rc=%d%s used=%d\n", SIOCDEVPRIVATE + offset, result,
                       result < 0 ? strerror(-result) : "", probeUsed);
                if (!result && probe[0]) printf("drvcmd:   reply=%s\n", probe);
            }
            return 0;
        }
        error = wifi_drv_command(iface, command, length, reply, sizeof(reply), &used);
        printf("drvcmd: iface=%s len=%zu rc=%d", iface, length, error);
        if (error < 0) printf(" (%s)", strerror(-error));
        printf(" used=%d\n", used);
        if (reply[0]) printf("drvcmd: reply=%s\n", reply);
        if (error < 0) {
            printf("drvcmd: il comando non e' arrivato al driver (vedi dmesg per \"unknown ioctl\")\n");
            return 1;
        }
        return 0;
    }
    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--force")) sAllowChannelLadder = 1;
    if (argc >= 2 && !strcmp(argv[1], "scan")) {
        /* ground truth: what a real console's advertisement looks like, to compare with ours */
        unsigned seconds = 3;
        int channel = 0;
        for (int i = 2; i < argc; ++i) {
            if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = (unsigned) atoi(argv[++i]);
            else if (!strcmp(argv[i], "--channel") && i + 1 < argc) channel = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--follow")) channel = 0; /* no retune: current channel */
        }
        int found = wifi_sniff_adv(seconds, channel);
        printf("ldndroid scan: %d advertisement LDN%s\n", found,
               found > 0 ? "" : " (nessuno: stanza assente, canale sbagliato o monitor non attivo)");
        return found < 0 ? 1 : 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "keys")) {
        return keys_report(argc, argv);
    }
    if (argc >= 2 && !strcmp(argv[1], "host")) {
        return host_standalone(argc, argv);
    }
    if (argc >= 2 && !strcmp(argv[1], "preflight")) {
        /* one command that answers every question a live session used to answer with a failed run */
        return wifi_preflight(argc > 2 ? argv[2] : NULL) ? 1 : 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "serve")) {
        int port = DEFAULT_PORT;
        for (int i = 2; i + 1 < argc; i += 2) {
            if (!strcmp(argv[i], "--port")) {
                port = atoi(argv[i + 1]);
                if (port <= 0 || port > 65535) port = DEFAULT_PORT;
            }
        }
        return serve(port);
    }
    fprintf(stderr,
            "uso: ldndroid probe | ldndroid aptest | ldndroid selftest [modulo]\n"
            "       | ldndroid keys [--keys FILE] | ldndroid scan [--seconds N] [--channel C]\n"
            "       | ldndroid decode <hex dell'advertisement>\n"
            "       | ldndroid assoc <bssid> <ssid> <passphrase> [ifname] [--seconds N] [--channel C]\n"
            "       | ldndroid join <bssid> <ssid> <data-key-hex> [ifname] [--channel C] [--seconds N]\n"
            "  --eapol <pmk-hex>: control port su 0x888e con una PMK qualsiasi, per vedere se la\n"
            "           stanza ha un authenticator (se non manda 1/4, non ce l'ha)\n"
            "  --plain: associazione aperta, senza RSN ne' privacy (qcacld rifiuta una PSK\n"
            "           senza PMK: status 1025)\n"
            "  join: la stanza non ha authenticator: si entra installando il data key LDN come\n"
            "        chiave CCMP e parlando sulla control port 0x88b7 (il canale dati del LDN)\n"
            "  assoc: associazione alla stanza via nl80211 (CMD_CONNECT con la PSK), senza\n"
            "         passare dalla selezione di rete di Android: esito = associazione + 4-way\n"
            "  --channel: salta la scansione (che e' EBUSY se un altro processo ha la radio)\n"
            "  scan --channel C: prova a sintonizzare il monitor (di norma fallisce su qcacld);\n"
            "             senza --force resta in follow mode invece di spegnere il Wi-Fi\n"
            "  scan --force:    consente la scalata distruttiva (wlan0 giù, poi svc wifi disable)\n"
            "  scan --follow: non cambia canale, ascolta quello corrente (utile mentre la\n"
            "             stanza e' in onda: la radio e' gia' sintonizzata)\n"
            "       | ldndroid host [--channel N] [--name X]\n"
            "       [--keys FILE] [--visible] [--no-pia]\n"
            "       [--adv gcm|plain] [--addr3 ap|bc] [--scene N]\n"
            "       [--dump-adv] [--adv-probe] [--ldn-version N] [--adv-tx monitor]\n"
            "       [--adv-selfcheck]\n"
            "  --visible: SSID in chiaro (comodo per i test col telefono; la Switch\n"
            "             preferisce la stanza nascosta, che resta il default)\n"
            "  --no-pia: ponte Pia spento, datagrammi grezzi come prima (per confronto)\n"
            "  --adv:    tipo di cifratura dichiarato nell'advertisement (gcm = default)\n"
            "  --addr3:  indirizzo 3 del frame (ap = BSSID, bc = broadcast come GB-Link)\n"
            "  --scene:  game mode nell'advertisement (default 22287, Direct Corner FRLG)\n"
            "  --adv-tx: nl80211 (default) o monitor: su alcuni chip CMD_FRAME viene accettato\n"
            "             e mai trasmesso, mentre l'interfaccia monitor trasmette davvero\n"
            "  --ldn-version: versione LDN annunciata (default 4): se la console ha un\n"
            "             firmware molto piu' nuovo puo' scartare un advertisement vecchio\n"
            "  --dump-adv: stampa l'action frame esatto che va in onda (per confrontarlo con\n"
            "             una cattura)\n"
            "  --adv-selfcheck: con --adv-tx monitor, ascolta se stesso e dice se gli\n"
            "             advertisement escono davvero (una sola riga di risposta)\n"
            "  --adv-probe: verifica con i contatori dell'interfaccia se il driver trasmette\n"
            "             davvero i frame che accetta (dont_wait_ack non lo direbbe)\n"
            "  selftest: prova un modulo alla volta (crypto-ladder, appdata, pia-crypto,\n"
            "             pia-modules, all)\n"
            "       | ldndroid preflight [ifname]   interfaccia, driver, rfkill, proprietari della\n"
            "       |                              radio, dominio, chiavi e una scansione vera\n"
            "       | ldndroid serve [--port N]\n");
    return 2;
}
