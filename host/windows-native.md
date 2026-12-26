# LDN su Windows senza Linux: cosa esiste davvero

Risposta breve: **portare il nostro codice `nl80211` su Windows non è fattibile**, ma esiste un
progetto che fa la stessa cosa su Windows in un modo diverso e già funzionante, `ldnd`
([`unlimitedcoder2/ldnrs`](https://github.com/unlimitedcoder2/ldnrs)). Vale la pena usarlo come
**demone radio** invece di riscrivere la parte bassa.

## Perché non si porta `nl80211` su Windows

Entrare in una stanza LDN richiede tre cose che su Windows **non hanno API pubblica**:

1. trasmettere frame 802.11 di gestione (l'advertisement della stanza) e associarsi scegliendo noi
   l'SSID/RSN;
2. ricevere frame su una control port con ethertype arbitrario (`0x88b7`);
3. installare a mano un data key CCMP.

L'`WLAN API` di Windows (`wlanapi.dll`) è un livello altissimo: fa "connettiti a questa rete" e
niente altro. L'unica strada ufficiale sarebbe un **NDIS Native 802.11 lightweight filter driver**
(WDK, firma del driver, test signing), cioè mesi di lavoro kernel-mode. Non è una scorciatoia
rispetto a un dongle da 10 € su Linux.

## Come fa `ldnd`, invece

`ldnd` gira **interamente in userspace** su Windows e aggira il problema così:

- include **LKL**, *Linux Kernel Library*: il kernel Linux compilato come libreria, in userspace;
- dentro LKL compila un **driver Wi-Fi Linux** (il codice vendorizzato è in
  `crates/ldn/ldnlkl/`, il Makefile linka `$(LKL_DIR)/tools/lkl/liblkl.a` e cross-compila con
  `--target=…mingw32`);
- prende l'adattatore USB direttamente con **WinUSB** (`crates/ldn/src/winusb.rs`), staccandolo da
  Windows.

Quindi: nessun driver kernel da firmare, nessun Linux da installare, ma **solo gli adattatori USB
supportati** (la famiglia Realtek AC1300 citata anche in [docs/04-root-wifi.md](../docs/04-root-wifi.md)).
La tua scheda interna non è utilizzabile da lì, esattamente come non lo è per LDN su Linux.

## L'interfaccia che ci riguarda: un named pipe documentato

`ldnd` espone il protocollo **v7** su `\\.\pipe\ldnd`, documentato in
`docs/daemon-protocol.md` del suo repo:

| | |
|---|---|
| frame | `op` u8, `sub_op` u8, `request_id` u32, `body_length` u32, body |
| op | `0x01` Hello · `0x02` SubscribeLog · `0x03` Shutdown · `0x10` Ldn · `0x11` Nwm · `0x80` Reply · `0x81` Event · `0x82` Data |
| sotto-operazioni LDN | `0x20` Scan · `0x21` ScanCancel · `0x30` **Connect** · `0x31` CreateNetwork · `0x32` CloseNetwork · `0x33` GetNetworkInfo · `0x40` SetApplicationData |
| vincolo | una sola rete per demone: un secondo `Connect` risponde `BUSY` |

Nel repo ci sono già client di riferimento in Python (`clients/python/scan_demo.py`,
`join_demo.py`, `host_demo.py`), quindi il protocollo è leggibile in pratica e non solo sulla carta.

Questo è il punto importante per il nostro progetto: **l'integrazione non è una radio, è un tubo**.
Il lavoro dal nostro lato sarebbe un backend "ldnd" che parla questo protocollo e mappa
`Connect` / `Data` sul ponte Pia che l'emulatore già usa. È lavoro limitato e isolato, e rende
l'emulatore utilizzabile **su Windows senza Linux**.

## La domanda da farsi prima

Un demone Windows risolve il problema radio **solo se l'emulatore gira su Windows**. Se il gioco
deve girare sul telefono, la radio deve stare vicino al telefono: a quel punto il PC serve come
host Linux (vedi [`linux.md`](linux.md)), non come Windows.

| obiettivo | strada | costo |
|---|---|---|
| giocare **sul telefono** | host Linux (dual boot / live USB / VM) + dongle **AR9271** | ~10 €, nessun codice nuovo |
| emulatore **su Windows** | Windows + adattatore Realtek AC1300 + `ldnd`, e da noi il backend `ldnd` (protocollo v7) | un adattatore + lavoro nostro, zero Linux |
| Windows **e** telefono | dongle AR9271 sulla VM Linux **più** ponte di rete verso il telefono | ~10 € + il ponte già esistente |

## Stato e rischi di `ldnd`

- progetto piccolo (3 stelle) e giovane: ultimo push settembre 2026, quindi va provato prima di
  costruirci sopra;
- dipende dalla famiglia di adattatori che supporta: comprare l'adattatore **dopo** aver verificato
  che sia nell'elenco supportato, non prima;
- la licenza del suo driver vendorizzato va verificata prima di distribuire qualcosa che lo
  incorpora (il nostro `native/ldndroid` è già separato per questo motivo, vedi
  [docs/06-ldn-nativo.md](../docs/06-ldn-nativo.md)).

## Cosa serve sapere per procedere

1. il gioco deve girare sul telefono o sul PC?
2. se sul PC: quale adattatore USB si può comprare/collegare, e `ldnd` lo supporta?
3. se sul telefono: si accetta un host Linux accanto a Windows (dual boot, live USB o VM)?
