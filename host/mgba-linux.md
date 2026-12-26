# mGBA gira su Windows, eccome. È la radio che non c'è

Risposta secca alla domanda "perché non usiamo mGBA su Windows": **si può, e il fork lo prevede
esplicitamente.** Il README di `mgba_LDN` dice che è pensato «per Windows quando si usa un
computer e per Android quando si usa un telefono». Il problema non è l'emulatore: è ciò che gli
sta sotto.

## Su Windows mGBA_LDN parla con due sole cose

Dal menu *Emulation → Wireless Adapter* del fork, le voci che arrivano a una Switch sono due:

| modalità | cosa serve | costo |
|---|---|---|
| **ESP32** | una board ESP32 con il firmware GB-Link, via seriale USB | ~10–15 € |
| **ldnd** | un adattatore USB Wi-Fi *compatibile* (AC1300 e simili) + `ldnd.exe`, protocollo 7, solo Windows | ~20–30 € |

Non esiste una terza voce che usi la scheda interna del portatile. Non è pigrizia degli autori: su
Windows non ci sono API per trasmettere frame 802.11 arbitrari, ricevere una control port con
ethertype scelto da noi e installare a mano un data key. Servirebbe un *NDIS Native 802.11
lightweight filter driver* firmato. Per questo `ldnd` fa una cosa diversa e furba: si porta dentro
un kernel Linux (LKL) e un driver Wi-Fi, e prende l'adattatore via WinUSB.

Quindi: **mGBA su Windows non è il collo di bottiglia. L'adattatore sì.** Windows + zero acquisti +
scheda interna = nessuna via, non perché manchi mGBA ma perché manca la radio.

## La via gratis, che è tutta Linux

La nostra `ldndroid` è la stessa idea (impersonare la board ESP32 verso l'emulatore) realizzata con
le API del kernel Linux. Ed è l'unica implementazione che può usare la **scheda interna** di un
portatile. Da qui la conseguenza, che è la cosa importante da capire:

> l'emulatore può stare dove si vuole, la radio deve stare su Linux.

Se il gioco va bene anche sul portatile, il percorso senza acquisti è **una macchina sola**:

```
Linux sul portatile (live USB, dual boot)
├─ scheda Wi-Fi interna, se mac80211  ← la radio
├─ ldndroid serve                     ← il nostro demone, parla il protocollo GB-Link
└─ mGBA_LDN (build Linux) in modalità ESP32 ← il gioco
```

Niente ponte USB, niente telefono, niente dongle. Manca però un pezzo che ho verificato nel
sorgente del fork: il backend ESP32 ha una porta seriale **implementata solo per Windows**.
In `src/gba/sio/esp32/esp32-serial.c` la parte che apre il dispositivo è sotto `#ifdef _WIN32`
(`CreateFileA`, `COMMTIMEOUTS`, enumerazione dei `COM`), e altrove è uno *stub*:

```c
// The backend only ever calls the Esp32Serial* functions below. They forward to whichever
// implementation is installed: the built-in one for this platform (Windows COM port; a stub
// elsewhere) unless a host application - e.g. an Android app that owns the USB permission and
// device handle - replaces it with Esp32SerialSetOps.
```

È esattamente la seam che la nostra app Android usa già (`Native.setUsbLink`). Su Linux servono
quindi due cose piccole:

1. **nel fork**: una cinquantina di righe che implementino `Esp32SerialOps` con una porta seriale
   POSIX (`open` + `termios`; oppure direttamente uno pseudo-terminale, `openpty`);
2. **nel nostro demone**: la stessa cosa che oggi fa `serve` ma su quel dispositivo, cioè
   `serve --serial /dev/pts/N` (o `--pty`), che il protocollo GB-Link lo parla già
   (`native/ldndroid/ldn_wire.c`).

Nota: l'alternativa senza toccare il fork è dare al frontend Linux la stessa seam che usa
l'applicazione Android, ma significa costruirci un frontend; la patch seriale è molto più piccola.

## Riepilogo, per decidere

| dove gioco | radio | acquisti | lavoro nostro |
|---|---|---|---|
| **portatile, Linux** | scheda interna (se mac80211) | **nessuno** | seam seriale nel fork + `serve --serial` |
| portatile, Windows | ESP32 oppure AC1300 + `ldnd` | 10–30 € | backend ldnd (protocollo 7) |
| telefono | ESP32 via USB-C | ~10–15 € | niente, è la via certa del progetto |
| telefono | interna (qcacld) | — | bloccata: `status 1025` |
| telefono + portatile radio | interna del portatile, Linux | nessuno | ponte USB, [`phone-pc-bridge.md`](phone-pc-bridge.md) |

Il criterio che hai dato — «la più fattibile senza comprare adattatori» — indica la **prima riga**.
L'unica cosa che la può fermare è il driver della scheda: `host/detect.ps1`, `host/detect.sh`.
