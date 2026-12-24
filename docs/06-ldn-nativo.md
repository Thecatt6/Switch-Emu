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

## Stato e piano (milestone)

| M | Cosa | Stato |
|---|---|---|
| M0 | Demone + protocollo seriale E2E (HELLO/BEGIN/KEYS/DONE/sessioni) | ✅ |
| M0 | App: modalità "LDN nativo (root)", `DaemonLink` via `su`, binario nell'APK (estrazione ok) | ✅ |
| M1 | **Probe reale sul telefono (A53 5G)**: AP ✅ monitor ✅ station ✅, canali 1-13, hostapd/wpa_supplicant presenti → **telefono compatibile** | ✅ |
| M2 | **Scan LDN nel demone**: `LDN_SCAN` via nl80211 (TRIGGER_SCAN + GET_SCAN), beacon "Nintendo" → eventi `LDN_ROOM` (IEs raw in hex); `LDN_PONG`, `LDN_ADAPTER host`, `LDN_INFO` compatibili firmware | ✅ codice, ⏳ test sul campo |
| M3 | **Sessione joiner**: decodifica advertisement (serve M4) + associazione (wpa_supplicant vendor o nl80211 CONNECT) + UDP + bridge RFU1 (`LDN_BRIDGE_START`) | ⏳ |
| M3b | **Host**: AP via nl80211 START_AP o hostapd vendor + advertisement nei beacon + DHCP | ⏳ |
| M4 | Chiavi: port `ldn_keys.c` (key ladder CCMP, SHA256) + auth (`ldn_auth_*`) — abilita la decodifica/creazione stanze reali | ⏳ |
| M5 | Scambio completo Rosso Fuoco ↔ Switch, solo telefono | ⏳ |

Note dal campo (A53 5G, `scsc_wlbt`): i dump nl80211 funzionano dopo i fix v5 (iftype flag-style +
frequenze ri-avvolte); GET_SCAN è tornato vuoto nel probe (cache consumata o filtro HAL) — il
piano B per l'M2 è un'interfaccia monitor dedicata (il driver dichiara il supporto) con cattura
beacon via AF_PACKET. Il test M2 dirà quale strada serve.

## Risultati sul tuo telefono (avanzamento)

- ✅ root sì; **`wpa_supplicant` e `hostapd` presenti** in `/vendor/bin/hw/` → la strada radio
  standard è disponibile sul tuo dispositivo
- ✅ probe v1: **AP, monitor e station supportati dalla radio** (esattamente le capability che
  servono, come un ESP32)
- ⚠️→✅ probe v4 (Galaxy A53 5G, SM-A536B, Exynos 1280, driver **`scsc_wlbt`** Samsung WLBTA,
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
