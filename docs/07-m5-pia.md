# M5 — scambio completo Rosso Fuoco ↔ Switch, solo telefono

Obiettivo: il giocatore su mGBA (telefono 1) e il giocatore sulla Switch si vedono e scambiano
davvero, con la radio del telefono al posto della board ESP32. M3b (stanza LDN) è il livello
sotto: quella parte è fatta e verificata sul campo (`adv path=freq+dontwaitack`, stanza in onda).

## Perché serve altro: due protocolli da tradurre

```
mGBA (FRLG) ── RFU GBA ──▶ wire seriale GB-Link ──▶ ldndroid ── LDN/Pia ──▶ Switch
```

- **lato GBA**: il gioco parla il *wireless adapter* (RFU): beacon, comandi, stream di link.
  L'emulatore ce lo consegna già impacchettato nei frame seriali del protocollo GB-Link
  (kind 6/7: `GB_FRAME` / `GB_STREAM`).
- **lato Switch**: il gioco parla **Pia** su UDP dentro la stanza LDN: datagrammi cifrati
  AES-GCM, corpo compresso zstd, messaggi affidabili con ack, sincronizzazione di stanza.

In GB-Link il ponte è l'ESP32 (`pia_bridge.c` + `pia_host.c` + `pia_link.c` + `trade_shim.c`,
≈ 5.300 righe). Qui lo fa il demone, con codice nostro e senza dipendenze esterne.

## Componenti e stato

| Pezzo | Cosa fa | Stato |
|---|---|---|
| `ldn_pia_crypto.{h,c}` | envelope datagramma (magic `32 ab 98 64`, tag GCM **8 byte**, nonce = netId ⊕ IP sorgente + seed), CRC32, zstd raw block | ✅ **fatto** |
| decoder zstd | leggere i corpi **compressi** della console | ✅ **fatto** (vendorizzato 1.5.6, BSD-3) |
| `ldn_pia_message.{h,c}` | messaggi Pia: `bit(size/proto/flags/skip)` + size BE + protocollo + payload (protocol 10 = dati di gioco) | ✅ **fatto** |
| `ldn_pia_link.{h,c}` | framing RFU1: `WT` (dati), `WK` (ack), `WC` (connect), `WA`/`WD` (join/leave), con rifiuto di frame ignoti o troncati | ✅ **fatto** (crediti e finestra: ⏳) |
| `ldn_pia_session.{h,c}` | sessione **tollerante**: decifra, deduplica (ring 512), scompatta, smista i messaggi, coda di uscita con retry e descarico, contatori | ✅ **fatto** (main loop del `pia_host`: ⏳) |
| `ldn_pia_bridge.{h,c}` | glue stanza ↔ sessione ↔ frame W: datagrammi della console → emulatore, payload dell'emulatore → console | ✅ **fatto**, **acceso** in `host` e in serve (`LDN_PIA_STARTED`) |
| `trade_shim` | compensa la differenza di ritmo GBA↔Switch (passo di standby extra dopo uno scambio, reinvii, scarto dei report del d-pad) | ⏳ |
| `pia_bridge` | glue: beacon RFU ↔ app data della stanza, presenza Union Room, host/join | ⏳ |

## Dettagli già fissati dal riferimento (non vanno reinventati)

- chiave di sessione: `AES-ECB(kSessionKey, SSID)` con
  `kSessionKey = 83 ca 7f ab 73 4c 34 63 3b 10 18 35 26 c1 e8 5b`
- `netId = CRC32(SSID[1..15])`
- nonce GCM (12 byte) = `netId ⊕ IPv4 sorgente` (4 byte BE) ‖ seed (8 byte dal campo 0x0D)
- layout datagramma: header 29 byte, poi **tag 8 byte**, poi ciphertext (il tag *precede* il corpo)
- un datagramma autentica solo contro l'IP che dichiara: un pacchetto spoofato non decifra
- zstd in uscita: blocco *raw* con prefisso `28 b5 2f fd 00 18` (forma canonica dell'host);
  verificato con un decoder zstd indipendente (python-zstandard)
- limiti: datagramma ≤ 1472, corpo gonfiato ≤ 12288, messaggi per datagramma ≤ 16

## Come si prova un modulo alla volta (senza console)

Ogni modulo è compilato **dentro** il demone con il suo self-test, quindi si prova sul telefono:

```sh
./ldndroid selftest              # tutti i moduli
./ldndroid selftest crypto-ladder   # key ladder, advertisement, auth
./ldndroid selftest appdata         # app data FRLG (header Pia + record base85)
./ldndroid selftest pia-crypto      # envelope Pia, CRC32, zstd (raw + decoder)
./ldndroid selftest pia-modules     # messaggi, frame W e sessione, con console simulata
./ldndroid selftest pia-bridge      # stanza ↔ sessione ↔ frame W (console ed emulatore simulati)
```

`pia-modules` non si ferma al primo errore: ogni controllo stampa `ok`/`FAIL` e la riga
finale dice quanti ne sono caduti, così un run solo mostra *tutti* i problemi. La console
simulata usa la stessa crittografia, quindi il test verifica anche il round-trip completo
(il nostro datagramma viene decifrato, scompattato e riletto come messaggi).

`pia-bridge` va oltre: prende un datagramma "dalla stanza", controlla che ne esca un frame `WT`
per l'emulatore con dentro il payload originale, poi prende un frame `WT` "dall'emulatore" e
controlla che la console simulata riesca a decifrare ciò che gli arriva — più un frame spazzatura
che deve solo incrementare `bad`. Nessuna radio, nessun root: i due sink (`set_frame_sink`,
`set_datagram_sink`) sostituiscono filo e stanza.

Esce `0` se il modulo passa, `1` se qualche controllo fallisce, `2` con un nome sconosciuto
(elenca i moduli disponibili). I check sono gli stessi che la CI esegue come binari separati
(`scripts/build-ldndroid.sh --host`): un modulo nuovo = un file `ldn_*.c` + un
`test_*.c` che espone `ldn_test_<nome>()` + una riga nel registro di `ldn_selftest.c`.

## Prossimi passi

1. ~~decoder zstd~~: fatto, vendorizzato (`third_party/zstd`, solo decompressione,
   single-thread, niente formati legacy) e verificato con vettori compressi prodotti da
   un'implementazione indipendente.
2. ~~`pia_link`~~: fatto (framing, 5 tipi di frame + rifiuti). Restano **crediti/ack** e la
   finestra di trasmissione del `pia_host` vero (1274 righe): la sessione attuale manda un
   messaggio per datagramma con retry a 120 ms e scarta dopo 3 tentativi — sufficiente per il
   primo scambio, da raffinare se il campo mostra perdite.
3. `pia_host`: join/leave dei membri e sincronizzazione di stanza; oggi la sessione
   registra i membri e ricorda l'ultimo che ha parlato (`peerId`), che è quanto serve al
   primo scambio.
4. `trade_shim` + `pia_bridge` (3098 righe): l'ultimo miglio, da tarare **solo** col test reale.

## Se il gioco non vede la stanza

Sintomo tipico: la rete compare nelle impostazioni Wi-Fi della console ma il gioco non la elenca.
Il beacon (hostapd) arriva, quindi il problema è nell'**action frame** dell'advertisement, che è
l'unica cosa che il gioco guarda. Non è visibile dal nostro lato (con `dont_wait_ack` il driver
non riporta se il frame è partito), quindi si prova per combinazioni:

```sh
./ldndroid host --adv gcm   --addr3 ap     # default
./ldndroid host --adv gcm   --addr3 bc     # indirizzamento del firmware GB-Link
./ldndroid host --adv plain --addr3 bc     # titolo che non ha mai abilitato AES-GCM
./ldndroid host --adv plain --addr3 ap
```

Cosa cambia: `--adv` sceglie il byte 0x21 del payload (1 = plain, 3 = AES-GCM) e con esso il
layout (hash SHA-256 a 0x28 e dati in chiaro a 0x48, oppure tag GCM a 0x28 e dati cifrati a
0x38); `--addr3` sceglie l'indirizzo 3 del frame (BSSID corretto per 802.11, oppure broadcast
come fa l'ESP32). `--scene N` cambia il game mode nella session info, se il gioco filtra per
scena. La riga `LDN_ROOM started … adv-type=… addr3=…` dice sempre cosa si sta mandando.

## Se nemmeno `--adv`/`--addr3` cambiano qualcosa

Misurato sul campo: con `--addr3 bc` il driver rifiuta l'action frame (`-22` in tutte le
varianti) — su questo chip addr3 deve restare il BSSID. Con addr3 corretto il driver *accetta*
ma `--adv-probe` mostra `tx_packets +0`: il sospetto è che il frame venga scartato in silenzio
(su mac80211 il contatore può però non contare i management iniettati, quindi non è una prova).

Due modi per avere la prova diretta:

0. **Misurato**: con `scan --follow` (che non cambia canale e non tocca `wlan0`) la cattura
   funziona — 137 beacon della nostra AP — e vede **0 advertisement**. Quindi su questo chip
   `nl80211 CMD_FRAME` accetta il frame e non lo trasmette. Da qui `--adv-tx monitor`, oppure `--adv-tx vendor`: se il
   chip rifiuta il TX dall'interfaccia AP, si inietta (radiotap + frame) dall'interfaccia
   monitor, che invece riceve e trasmette sul canale corrente. Verifica: `scan --follow` in un
   secondo terminale deve vedere i nostri advertisement.
1. **`./ldndroid scan`** — mette una seconda interfaccia in monitor (o converte p2p0, come M2b),
   ascolta i canali 1/6/11 e stampa gli *action frame* con la firma LDN (`7f 00 22 aa 04 00 01 01`)
   in esadecimale, con `commid`, `scene`, `ssid`, `version` ed `enc` decodificati. Con un'altra
   console che ospita una stanza vera si ottengono i byte di riferimento; lanciato mentre la
   nostra stanza trasmette, dice se i nostri frame esistono davvero.
2. Il gioco di un'altra console non serve per il *join* (ogni gioco filtra per communication id),
   ma serve a produrre quella stanza di riferimento.

`--ldn-version N` annuncia una versione LDN diversa dalla 4: un firmware molto più nuovo della
console può rifiutare un advertisement con una versione che non conosce.

## Cosa si vede adesso sul campo

Con `./ldndroid host` (o `LDN_BRIDGE_START` dall'app) il ponte Pia parte da solo:

- ogni datagramma che arriva nella stanza viene provato a decifrare: se è Pia, i messaggi
  vengono inoltrati all'emulatore come frame `WT` (kind 6); se non lo è, il contatore
  `room drop` cresce e la stanza continua;
- `./ldndroid host --no-pia` spegne il ponte e lascia il percorso grezzo (kind 4/5), utile
  per confrontare;
- la riga `PIA primo payload dalla console (N B): …` compare **appena** arriva il primo
  messaggio di gioco: è la prova che la console parla Pia e che la chiave è giusta;
- in `host` il ponte riporta da solo la riga di stato ogni 10 s, senza bisogno dell'app;
- `LDN_PIA_STATUS` dall'app restituisce `LDN_PIA_STATS rx=… dec-fail=… dup=… p10=…
  | tx=… retry=… drop=… | toRoom=… toWire=…`: è lì che si legge se la console sta
  davvero parlando Pia (atteso: `dec-fail` fermo a 0 e `p10` che sale).

Nessuno di questi passi richiede la console accesa: 1–3 si verificano con self-test e con un
peer simulato; il 4 richiede il campo.
