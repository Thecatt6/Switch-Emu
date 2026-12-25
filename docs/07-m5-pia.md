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
| `pia_link` | framing RFU1 (kind 6/7) ↔ flusso Pia | ⏳ |
| `pia_host` | stato sessione Pia: join, ack affidabili, sync stanza, membri | ⏳ |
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
```

Esce `0` se il modulo passa, `1` se qualche controllo fallisce, `2` con un nome sconosciuto
(elenca i moduli disponibili). I check sono gli stessi che la CI esegue come binari separati
(`scripts/build-ldndroid.sh --host`): un modulo nuovo = un file `ldn_*.c` + un
`test_*.c` che espone `ldn_test_<nome>()` + una riga nel registro di `ldn_selftest.c`.

## Prossimi passi

1. ~~decoder zstd~~: fatto, vendorizzato (`third_party/zstd`, solo decompressione,
   single-thread, niente formati legacy) e verificato con vettori compressi prodotti da
   un'implementazione indipendente.
2. `pia_link`: port del framing RFU1 (608 righe) + test con frame sintetici.
3. `pia_host`: macchina a stati della sessione (1274 righe), testabile con un peer simulato.
4. `trade_shim` + `pia_bridge` (3098 righe): l'ultimo miglio, da tarare **solo** col test reale.

Nessuno di questi passi richiede la console accesa: 1–3 si verificano con self-test e con un
peer simulato; il 4 richiede il campo.
