# LDN nativo: scambi senza ESP32, solo telefono (root)

**Stato: in costruzione.** Questa doc descrive il progetto avviato in `native/ldndroid/`: usarlo
richiede che la parte radio sia completata (piano di seguito). La via certa oggi resta l'ESP32
(`docs/01-guida-rapida.md`).

## Perché è fattibile (e cosa fa l'ESP32 in realtà)

Dal firmware GB-Link (`firmware/common/ldn_host.c`, `ldn_probe.c`, `ldn_keys.h`) emerge il modello
radio di LDN, molto più standard di quanto si pensi:

| Ruolo | ESP32 (firmware) | Significato |
|---|---|---|
| **Host** | `WIFI_MODE_AP` + beacon custom via `esp_wifi_80211_tx(WIFI_IF_AP, frame, 24+len, true)` | soft-AP: la rete esiste davvero, i beacon contengono l'advertisement LDN |
| **Joiner** | `WIFI_MODE_STA` + `esp_wifi_set_channel` + associazione standard | il joiner **si associa come uno station Wi-Fi normale** all'host |
| **Dati** | frame `LDN_UDP` / tipi 4-5 del protocollo seriale | il traffico LDN viaggia come **datagram UDP** su IPv4 (indirizzi tipo `169.254.S.x`) |
| **Chiavi** | `ldn_keys.c`: master → kek → generation → SHA256, chiave **CCMP** della rete | cifratura WPA2-CCMP con chiavi derivate dalle `prod.keys` |

Cioè: **LDN = associazione Wi-Fi standard + advertisement nei beacon + UDP + CCMP con chiavi derivate.**
Nulla richiede API radio esotiche: serve controllo su AP/associazione/chiavi — che su Android con
root si ha con gli strumenti già presenti nel sistema.

## Architettura scelta: "ESP32 software"

Il demone `ldndroid` gira con root sul telefono e **impersona la board ESP32** verso l'emulatore:
stesso protocollo seriale documentato (frame COBS + comandi testuali `LDN_*` + datagram UDP).
Il core mGBA non cambia una riga: `Esp32SerialSetOps` è già una seam, e il bridge JNI esistente
(`read`/`write`/`present` via `Native.setUsbLink`) viene puntato a un socket invece che all'USB
(`DaemonLink.java`). Nuova modalità app: **"LDN nativo (root)"** nel menu Wireless adapter.

```
Emulatore (core mGBA, invariato) → Esp32SerialSetOps → JNI → DaemonLink.java
    → socket TCP loopback (default 54242) → ldndroid (root) → radio nl80211/hostapd/wpa_supplicant → Switch
```

Perché un demone separato e non tutto in-process: le operazioni radio (nl80211, hostapd,
wpa_supplicant, cambio canale) richiedono **CAP_NET_ADMIN**; l'app gira con il suo UID e il root
Magisk arriva eseguendo `su`. Il demone parte via `su -c <nativeLibraryDir>/libldndroid.so serve`
(ship nell'APK come `libldndroid.so`), l'app vi si collega su loopback.

## Mappatura esp_wifi → Android/Linux

| Firmware (esp_wifi) | Android con root | Note |
|---|---|---|
| `esp_wifi_set_mode(WIFI_MODE_AP)` + config | **hostapd** con config generata dal demone (SSID/chiave/canale/vendor IEs) | `/system/bin/hostapd` o `/vendor/bin/hostapd` su molti dispositivi; altrimenti binario statico nell'APK |
| beacon custom `esp_wifi_80211_tx` | `vendor_elements=` di hostapd (l'advertisement è una serie di IEs nel beacon) — da verificare sul campo; piano B: interfacce AP+monitor affiancate e injection | il formato dell'advertisement è in `ldn_host.c` (`ldn_host_encode_advertisement`) |
| `esp_wifi_set_channel` | `hostapd channel=` (host) / `iw dev wlan0 set channel` (joiner scan) | canali 1/6/11 |
| scan + `ldn_probe.c` (beacon custom RX) | `iw dev wlan0 scan` (vendor IEs nel dump) o monitor mode | root richiesto |
| associazione joiner + CCMP | **wpa_supplicant** con config generata (PSK = chiave di rete derivata) | `wpa_supplicant` esiste sempre in Android; da fermare prima l'istanza di sistema |
| UDP su `169.254.S.x` | socket UDP normali nel demone | assegnazione IP: DHCP dell'AP o statico |
| `ldn_keys.c` (key ladder) | port del codice in `native/ldndroid/` (AGPL) + `prod.keys` caricate via `LDN_KEY` | le chiavi restano solo sul dispositivo |

## Licenze

Il protocollo seriale lato mGBA è MPL-2.0 e documentato (`mgba/src/gba/sio/esp32/esp32-wire.h`).
Il codice **derivato** dal firmware GB-Link (`ldn_wire.c` oggi; i moduli chiavi/adv in futuro) è
**AGPL-3.0** e vive solo in `native/ldndroid/` (vedi `LICENSE.md` lì): il resto della repo resta MPL-2.0.

## Risultati sul campo — round 2 (hostapd NOSTRO, 2026-12-25)

Il vendor `/vendor/bin/hw/hostapd` fa **segfault istantaneo** (exit 139, primo piano,
interfaccia pulita): le "reti visibili" dei test precedenti erano **beacon fantasma** del
firmware dopo start_ap parziale (nessun processo vivo → nessuna associazione).
→ CI dedicata: hostapd 2.11 statico per arm64 (`.github/workflows/build-hostapd.yml`,
ricetta: CFLAGS nel .config NON da cmdline, CONFIG_INTERNAL_LIBTOMMATH, no DRIVER_HOSTAP,
no DPP/SAE/OWE/PASN, -lm, shim bionic in_addr_t, **anchor TLS 64B con -fno-emulated-tls**,
invariante bionic arm64: p_align>=64 E p_vaddr%64==0 — verificata da `.github/scripts/check-tls.py`).

| Test (hostapd nostro su wlan0, AP aperto ch6) | Esito |
|---|---|
| `hostapd -v` → v2.11, AP-ENABLED | ✅ |
| telefono 2 → TestLDN **ASSOCIATO** (`AP-STA-CONNECTED`, assoc-resp trasmessa via nl80211 device SME) | ✅ |
| L2 bidirezionale: ARP reply (ip neigh lladdr visibile) | ✅ |
| DHCP | non serve: la stanza LDN usa IP link-local statici (169.254.x.x, come GB-Link) |
| associazione con hostapd VENDOR | (fantasma) — vendor è rotto, non usarlo MAI |
| **esito di `CMD_FRAME`** | ⚠️ **inaffidabile**: nel sorgente del kernel (qcacld-3.0, `wlan_hdd_p2p.c`) `__wlan_hdd_mgmt_tx()` chiama `wlan_cfg80211_mgmt_tx()` e poi **restituisce sempre 0**, scartando lo status. Verificato sul campo: 146 frame "accettati", 0 in onda (cattura con `scan --follow`). La sola verifica valida è lo sniffer |
| **via alternativa** | qcacld espone il comando `SENDACTIONFRAME` (`wlan_hdd_ioctl.c`), che costruisce lui l'action frame e aborta gli scan in corso: percorso pensato per l'invio immediato di frame action |
| **monitor "one way"** | qcacld converte una netdev in monitor ma **rifiuta il ritorno** (`SET_INTERFACE` → `EOPNOTSUPP`/`EINVAL`, anche a interfaccia giù). Dopo una cattura `p2p0` resta monitor **fino al riavvio**, e un'interfaccia monitor non può trasmettere (`CMD_FRAME` → `ENETDOWN`). Conseguenza pratica: i test di trasmissione da `p2p0` vanno fatti **prima** di qualsiasi sniff, oppure dopo un riavvio |
| **canale del monitor** | non si imposta con nl80211 (`EBUSY`/`EINVAL`); il vendor espone `/sys/class/net/<if>/monitor_mode_channel` (`"<canale> <mac_id>"` → `wlan_hdd_set_mon_chan()`) |
| **monitor su p2p0 + AP attivo insieme** | ❌ il retype monitor uccide i beacon/la stazione dell'AP: **non coesistono su qcacld/qca6490** |
| injection da monitor (deauth AF_PACKET) | ❌ non arriva al client |
| TX frame arbitrari | **via nl80211 CMD_FRAME sull'interfaccia AP** (il driver TX-esce assoc-resp costruite da hostapd → path dimostrato; iw 6.17 di questo telefono NON ha `iw dev X frame`) |

**Architettura M3b confermata sul campo**: il demone (ldndroid) genera la config hostapd
(SSID = 16B random esadecimali, hidden, WPA2-CCMP con wpa_psk dalla key-ladder M4, canale
1/6/11), lancia hostapd NOSTRO (embeddato nell'APK), gestisce la sessione LDN (auth + UDP
+ RFU1) e trasmette l'advertisement come **action frame 0xD0 via nl80211 CMD_FRAME**
sull'interfaccia AP — niente monitor in modalità HOST (monitor solo per il caso JOIN).


## Stato e piano (milestone)

| M | Cosa | Stato |
|---|---|---|
| M0 | Demone + protocollo seriale E2E | ✅ |
| M0 | App: modalità "LDN nativo (root)", DaemonLink, binario nell'APK | ✅ |
| M1 | Probe sul telefono: **radio compatibile** (AP/station/monitor dichiarati) | ✅ |
| M2 | `LDN_SCAN` nl80211 + `LDN_ROOM` eventi + comandi firmware-compatibili | ✅ codice |
| M2b | Monitor retype + cattura AF_PACKET (piano B cache) | ✅ codice |
| **M3a** | **hostapd AP verificato sul campo** (beacon visibili!) + `ldndroid aptest` | ✅ **VERIFICATO** |
| M3b | `LDN_CONFIG` reale: config hostapd con advertisement nei beacon + sessione UDP + bridge RFU1 | ⏳ (ultimo pezzo radio) |
| M4 | Chiavi: port `ldn_keys.c` (key ladder CCMP) + auth `ldn_auth_*` | ⏳ |
| M5 | Scambio completo Rosso Fuoco ↔ Switch, solo telefono | ⏳ |

Nota: la scan T5 non ha visto la stanza della Switch in quel run (cache OneUI + sintassi
corretta solo in un secondo momento): per il JOIN si rifà con `scan trigger freq 2437 duration
200 passive`; per l'HOST non serve più — trasmettiamo noi i beacon.

## Risultati sul tuo telefono (avanzamento)

- ✅ root sì; **`wpa_supplicant` e `hostapd` presenti** in `/vendor/bin/hw/` → la strada radio
  standard è disponibile sul tuo dispositivo
- ✅ probe v1: **AP, monitor e station supportati dalla radio** (esattamente le capability che
  servono, come un ESP32)
- ⚠️→✅ probe v4 (Galaxy A53 5G, SM-A536B, Exynos 1280, driver **`qcacld-3.0`** (Qualcomm `qca6490`),
  SELinux `u:r:ksu:s0`, CapEff pieno): **TRIGGER_SCAN accettato** e — decodificando i byte grezzi
  dei messaggi — **il dump NON era vuoto**: contiene `SUPPORTED_IFTYPES` (attr 32) come **flag**
  (iftype = tipo dell'attributo, ADHOC/STATION/**AP** visibili +3 oltre il troncamento) e
  `WIPHY_BANDS` (attr 22) con le frequenze. Il parser v4 leggeva i flag come valori u32 (bug:
  leggeva l'header stesso) e si aspettava annidamenti più semplici. Probe v5: gestione flag-style
  degli iftypes + scansione euristica delle frequenze nelle bande (le entrate sono ri-avvolte in
  attr annidati tipo 0 da questo driver). **Verdetto atteso: la radio supporta la modalità AP!**
- ✅ dalla build con `useLegacyPackaging`: **non serve più copiare `libldndroid.so` a mano** —
  l'installazione estrae le librerie native in `nativeLibraryDir` e il demone è subito eseguibile

## Provare subito il probe sul tuo telefono — niente da compilare

**Non serve il PC** (né JDK/NDK): il workflow compila già tutto. Due strade:

### A) Solo telefono, zero adb (consigliata)

1. Scarica l'APK dall'artefatto **`Switch-Emu-android-apk`** (tab Actions) e installalo.
2. Apri l'app → menu ☰ → **Wi-Fi probe (LDN nativo)** → concedi il root quando su lo chiede.
3. Il report appare in una finestra: copialo e mandamelo.

### B) Con adb ma senza toolchain

1. Scarica l'artefatto **`ldndroid-arm64`** dal workflow (il binario già compilato per il telefono).
2. Sul PC serve solo adb (niente SDK/NDK/JDK):

```sh
unzip ldndroid-arm64.zip
adb push ldndroid /data/local/tmp/
adb shell "su -c 'chmod +x /data/local/tmp/ldndroid && /data/local/tmp/ldndroid probe'"
```

(È lo stesso binario che l'APK porta dentro come `libldndroid.so`; la via A usa quello e non
richiede nulla.)

Manda l'output: con quello capiamo chip, modalità supportate e binari disponibili, e si sceglie
il percorso M2/M3 più adatto (e se serve un binario hostapd custom).

## Fase 2 — hostare la stanza e far entrare un telefono (test senza Switch)

`ldndroid host [--channel N] [--name X] [--keys FILE] [--visible]`

La stanza è un **AP aperto** (open system: è così che una Switch entra in una stanza LDN; il
livello WPA non esiste, la cifratura è nei payload LDN). La chiave CCMP della stanza serve solo
al livello LDN (M4), non al Wi-Fi.

Cose utili da sapere se il telefono non la vede o non entra:

- **Ctrl+C ferma anche hostapd.** Fino alla build `0d6c13d` il demone moriva lasciando hostapd
  orfano su `wlan0` con la vecchia config: da lì in poi la stanza "spariva" (AP fantasma non
  associabile). Ora all'avvio i processi hostapd con la nostra config vengono terminati
  (`LDN_ROOM` lo fa da solo) e SIGINT/SIGTERM/SIGHUP chiudono tutto in ordine.
- **SSID nascosto di default**: va aggiunta a mano sul telefono (nome = i 32 caratteri hex di
  `ssid=`, sicurezza **Nessuna**). Per i test è più comodo `--visible`: l'SSID appare nello scan.
- **DHCP minimo integrato**: un telefono vuole un lease prima di restare in rete (una Switch no:
  il suo IP arriva dall'auth LDN). All'avvio compare `LDN_ROOM dhcp ack ip=169.254.S.2 …`.
  Se il bind della porta 67 fallisce: `LDN_ROOM_ERROR NO_DHCP` → IP statico `169.254.S.2/24`,
  gateway `169.254.S.1`, DNS vuoto.
- **Righe di stato** ogni 15 s: `LDN_ROOM status ch=6 hidden=1 sta=1/1`; all'associazione
  `LDN_ROOM sta seen <mac>` (basta un frame L2 qualsiasi del dispositivo).
- Indirizzi: host sempre `169.254.S.1`, i partecipanti da `.2` in su (`S` = ultimo byte dell'SSID).

## Fase 3 — chiavi vere da `prod.keys` e Switch reale

`ldndroid host --keys /sdcard/prod.keys` accetta **direttamente** un `prod.keys` (nomi completi,
spazi e hex maiuscolo compresi): servono `aes_kek_generation_source`,
`aes_key_generation_source`, `master_key_12` (`master_key_00` è opzionale) — tutte chiavi già
presenti nel dump standard. In alternativa un file ridotto:

```sh
grep -iE '^(aes_kek_generation_source|aes_key_generation_source|master_key_00|master_key_12)' \
  /sdcard/prod.keys > /data/local/tmp/ldn.keys
```

Prima di avviare la stanza, verifica in due secondi quali chiavi vengono riconosciute (non
stampa i valori, solo i nomi):

```sh
./ldndroid keys                        # cerca ldn.keys, poi prod.keys nei percorsi soliti
./ldndroid keys --keys /sdcard/prod.keys
```

Esce `0` se ci sono tutte e tre (kek, gen, master12), `1` altrimenti, e dice se il file non è
leggibile o se i nomi non tornano.

All'avvio il log dice quali chiavi sono state riconosciute:

```
LDN_ROOM keys=prod.keys (kek=1 gen=1 master00=1 master12=1)   # vero: la Switch può entrare
LDN_ROOM keys=random (test mode: …)                            # solo test col telefono
```

Verifiche fatte sul codice prima del test con la console (`52ce9f5`…): l'advertisement
(header 68 byte, AAD = session info + ver/enc/size + nonce, tag GCM a 0x28, dati a 0x38) e la
coppia auth request/response (`0x88b7`, payload cifrato con la chiave derivata dal
`joiner_random`, challenge HMAC-SHA256 su 720/208 byte) sono **byte per byte identici** a
GB-Link `firmware/common/ldn_host.c`, il riferimento che funziona con le console.

Note per il test reale:

- LDN **v3** (fw 6.0–18.1) è quello implementato. Una console su fw 19+ parla **v4** (sessioni
  GCM, chiavi master diverse) e potrebbe ignorare la nostra stanza: se la Switch non la vede,
  il primo sospetto è la versione del firmware, non il Wi-Fi.
- La Switch non fa DHCP: il lease serve solo ai telefoni. Una console che entra compare come
  `LDN_ROOM auth request name=… app=… platform=…` e poi `LDN_ROOM member joined index=…`.

## Ruolo client: perché `cmd wifi connect-network` non può entrare nella stanza

La Switch ospita la stanza e il telefono prova a unirsi. La crittografia è verificata
(scala di chiavi, advertisement reale decifrato, SSID e passphrase derivate), ma
l'associazione Wi-Fi **non è ottenibile dal framework**:

- l'AP della stanza trasmette con **SSID nullo** nel beacon (32 byte a zero): per questo
  non compare in nessuna scansione;
- l'unico modo in cui un AP nascosto può entrare nella *scan cache* è rispondere a una
  **probe request diretta** con l'SSID. Misurato con lo sniffer: 6 `start-scan` forzati
  durante una finestra di 24 s → `31 management, 23 probe response`, **zero dalla stanza**
  (`74:84:69:0d:fd:80`). La console non risponde alle probe;
- la selezione di rete di Android lavora **solo sui risultati di scansione**, quindi una
  rete che non ci compare non viene mai scelta, qualunque cosa dica `connect-network`.
  Il log del supplicant lo documenta: `Scan probed for SSID '<ssid stanza>'` seguito da
  `Do not use results from externally requested scan operation for network selection`.

Conseguenza: la passphrase derivata non può essere validata con `cmd wifi`. Le tre
candidate restano non testate e vanno provate con un'associazione pilotata da noi
(`wpa_supplicant` su un vdev che non sia `wlan0`, oppure `NL80211_CMD_CONNECT` + EAPOL
nel demone).

Nota di contorno, verificata sul campo: un vdev lasciato in monitor da una run precedente
**non riceve alcun frame** (non è agganciato al phy), quindi la cattura va fatta dopo averlo
riciclato passando da station; e `SET_INTERFACE` verso il tipo `0` (UNSPECIFIED) viene
rifiutato — il ripristino corretto è il tipo `2` (station).
