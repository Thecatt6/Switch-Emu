# Guida rapida: scambi Rosso Fuoco telefono ↔ Switch

Cosa serve e come partire in 10 minuti.

## Hardware

| Cosa | Note |
|---|---|
| Telefono Android | Android 8.0+ (minSdk 26), arm64 |
| ESP32 **-S3** consigliato | è la "radio" LDN. Vanno bene anche C3/C6/classici con chip USB CP210x (per pokeldn); per questa app serve una board con USB nativo funzionante (S3 testata) |
| Cavo USB-C → USB-C **di dati** | non un cavo di sola ricarica |
| Switch o Switch 2 | con la versione Switch di Rosso Fuoco/Foglia Verde, stock (nessuna modifica alla console) |
| `prod.keys` della Switch | servono al firmware dell'ESP32 per criptare il traffico LDN. Estraele dalla **tua** console |

## 1. Installa l'APK

Scarica l'artefatto `Switch-Emu-android-apk` da GitHub Actions (o compila da solo, vedi
[02-build-apk.md](02-build-apk.md)), copialo sul telefono e installalo.

## 2. Flash dell'ESP32 con il firmware GB-Link Switch LDN

Due modi:

- **Web flasher** (consigliato, da PC con Chrome): apri
  [switch.gblink.io](https://switch.gblink.io/?from=gblink-launcher), collega l'ESP32 via USB,
  segui la procedura e carica le tue `prod.keys` quando richiesto.
- **Manuale**: repository [GB-Link/GB-Link-Switch-LDN](https://github.com/GB-Link/GB-Link-Switch-LDN)
  (firmware da flashare all'indirizzo 0x0000 con `esptool`).

Con firmware ≥ **2.1** sia il telefono che la Switch possono aprire la "stanza"; con firmware
precedenti deve hostare la Switch.

## 3. Prepara ROM e save

- Copia la tua ROM (es. `Pokemon - Rosso Fuoco (IT).gba`) in `/Internal storage/mGBA/ROMs/`.
  L'app chiede l'accesso completo allo storage al primo avvio: concedilo per avere la cartella
  visibile (altrimenti usa la cartella privata dell'app).
- La save è `<nome ROM>.sav` nella cartella `Saves` — puoi importare la save di altri emulatori
  dal menu ☰ → **Import save**.
- Per i primi test: parti da una save **dentro un Centro Pokémon** con **2+ Pokémon in squadra**
  (uno da scambiare, uno "incasso"). Lo scambio va sbloccato anche nella **versione Switch**:
  seguila lì come chiede il gioco (nel Rosso Fuoco originale servono Pokédex e 2 Pokémon catturati).

## 4. La prima connessione

1. Sul telefono: apri l'app, carica la ROM (menu ☰ → **Open ROM**).
2. Collega l'ESP32 alla porta USB del telefono con il cavo dati.
3. Menu ☰ → **Connect ESP32** → concedi il permesso USB. Nello stato in alto deve comparire
   `ESP32 connected` (attiva "ESP32 status" nelle Display settings per vederlo sempre).
4. Menu ☰ → **Wireless adapter** → **ESP32**.
5. Segui la procedura di scambio: [03-guida-scambi.md](03-guida-scambi.md).

## Se qualcosa non va

- **Non usare mai il fast-forward durante lo scambio.**
- Ricontrolla il cavo (dati, non ricarica) e che sia la porta USB **nativa** della board.
- L'app registra tutto il traffico wireless: menu → **Save diagnostic log** e confronta/invia
  il log (è in Downloads) se chiedi aiuto.
- Per diagnosticare la board c'è anche `esp32-link-test` upstream (app minimale che fa solo
  l'handshake con la Switch, con log condivisibile).
