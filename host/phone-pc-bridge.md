# Telefono + PC: radio sul PC, emulatore sul telefono, zero acquisti

La strada più economica non è la più corta, ma è precisa. Obiettivo: **il gioco resta sul
telefono** (dove l'app esiste già), **la radio che parla con la Switch è quella interna del PC**
(nessun dongle da comprare), e i due si parlano per **cavo USB**.

L'unica condizione che può far cadere tutto il piano è la scheda Wi-Fi del PC: se è fullmac
(`ath10k`, `brcmfmac`, `qcacld`), questa pagina non si applica e si torna alla domanda sul dongle
([`windows.md`](windows.md)). Il resto del piano, invece, non dipende dalla scheda.

## Perché il ponte è già quasi gratis

L'app non sa e non deve sapere dove gira il demone. `DaemonLink` apre una socket TCP verso
`127.0.0.1:54242` e da lì parla il protocollo seriale GB-Link con `ldndroid serve`. Quel link non
sa nulla di loopback: è TCP e basta.

```
telefono                                   PC (Linux, scheda interna)
┌───────────────────────┐                  ┌──────────────────────────────┐
│ app mGBA + DaemonLink │   cavo USB       │ ldndroid serve --port 54242  │
│  connect 127.0.0.1:..  │ ───────────────► │  └─ wlan0: stanza LDN        │
└───────────────────────┘   adb reverse    └──────────────────────────────┘
```

Con `adb reverse tcp:54242 tcp:54242` il `127.0.0.1:54242` del telefono finisce sul
`127.0.0.1:54242` del PC. Quindi **il demone non va cambiato**: resta in ascolto su loopback, e non
serve nemmeno una rete Wi-Fi di appoggio — cosa importante, perché la scheda del PC sarà occupata
dalla stanza.

## Cosa manca (due pezzi, entrambi nostri)

1. **App: modalità «demone remoto».** Oggi `DaemonLink.open()` lancia sempre
   `su -c libldndroid.so serve --port 54242` e poi si connette. Con il demone sul PC quel lancio va
   saltato, altrimenti il demone locale occupa la porta 54242 e si connette a sé stesso invece che
   al PC. È una preferenza (`daemon_remote`) più una decina di righe in `DaemonLink`.
2. **Demone: servire una stanza *altrui*.** Oggi `serve` monta `ldn_room` (noi siamo l'host:
   hostapd, il nostro IP `169.254.x.1`, UDP 12345, e il bridge Pia ci mette come *host*), mentre
   `join` è un diagnostico a sé: associa, installa il data key, guarda i frame e termina. Il pezzo
   che manca è far alimentare i frame della control port `0x88b7` alla macchina Pia **con il ruolo
   di guest, non di host**. È la parte di design, e va scritta con una radio vera sotto: senza
   hardware che associ, non è verificabile nemmeno in laboratorio.

## Ordine dei lavori (ogni passo può fermare i successivi)

1. **Identificare la scheda del PC** — `host/detect.ps1` da Windows, `host/detect.sh` da Linux.
   Se fullmac, stop: serve il dongle.
2. **Provare l'associazione dal PC** — Linux (live USB, dual boot, mai una VM per la scheda
   interna), `sh scripts/build-ldndroid.sh --host`, poi `join` come in [`linux.md`](linux.md).
   Questo passo risponde alla stessa domanda che sul telefono ha dato `status 1025`, ma su un'altra
   radio: se qui si associa, il progetto ha un host; se non si associa, il problema era più a monte
   e va guardato il driver, non il protocollo.
3. **Solo dopo**: il pezzo 2 del demone, con la radio del passo 2 sotto mano.
4. **Per ultimo** il pezzo 1 dell'app e il `adb reverse`, perché finché il passo 2 non passa non
   c'è niente da collegare.

## Comandi, quando il passo 2 funziona

```sh
# sul PC
./native/ldndroid/bin/host/ldndroid serve --port 54242

# sul PC, con il telefono in USB e il debug attivo
adb reverse tcp:54242 tcp:54242
```

Da lì il telefono, in modalità «demone remoto», si collega al PC come se il demone fosse locale.
Se il telefono non ha root, questa è anche l'unica strada che non richiede `su`: il demone gira su
un sistema dove root ce l'hai già per definizione.
