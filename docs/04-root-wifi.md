# E il root? Usare il Wi-Fi del telefono senza ESP32

*(aggiornamento: il progetto è **iniziato** — vedi [`native/ldndroid/`](../native/ldndroid/) e
[docs/06-ldn-nativo.md](06-ldn-nativo.md), con demone, app e probe già funzionanti e la parte
radio in costruzione. Questa doc resta l'analisi di fondo.)*

## Come fa iOS

L'app del post usa **API Wi-Fi private di Apple** per parlare LDN direttamente dalla radio del
telefono (il protocollo LDN lavora a livello *data link*: frame 802.11 gestiti dal driver, non
socket TCP/IP). Su iOS quelle API esistono ma sono private; su **Android non esiste alcuna API
pubblica o privata equivalente esposta alle app**: un'app normale non può né creare il canale LDN
né iniettare frame 802.11 arbitrari.

## Cosa si può fare su Android (con root)

Il telefono è un Linux: con root si possono usare gli stessi meccanismi che `ldnd` (il backend
Windows di unlimitedcoder2) usa con gli adattatori USB Wi-Fi compatibili:

1. **Modalità monitor / gestione raw via nl80211**: con `iw`/`nl80211` (root) si porta `wlan0`
   in una modalità che permette di trasmettere frame grezzi, e si implementa l'handshake LDN
   sopra.
2. **Ad-hoc/pseudo-IBSS**: alcune chip radio supportano ancora la modalità ad-hoc, su cui mappare
   i frame LDN.

Il punto critico è **la chip Wi-Fi del tuo telefono**: Qualcomm (WCN…), Broadcom (BCM4339/4359…)
e MediaTek hanno driver diversi, con supporto molto variabile a monitor/injection (e spesso
limitazioni del firmware). Gli adattatori USB che ldnd supporta (es. AC1300 Realtek) funzionano
proprio perché hanno driver Linux desktop con injection funzionante.

### Piano realistico, se vuoi provarci

1. **Porta `ldnd` su Linux/Android** (è Rust: [`unlimitedcoder2/ldnrs`](https://github.com/unlimitedcoder2/ldnrs)):
   sostituisci lo strato "USB Wi-Fi adapter" con nl80211 su `wlan0` (crate `neli` o chiamate a `iw`).
   Upstream dice che la conversione a Linux è fattibile "con relativa facilità" per chi ha esperienza.
2. **Prova la tua chip** prima di tutto: da Termux+Adb root o recovery, `iw phy` e verifica
   `monitor` e le `supported interface modes`; fai un test di injection con
   `aireplay-ng`/`hcxtools` o `lorcon`. Se la chip non inietta, quella strada finisce lì.
3. **Inquadralo come daemon**: l'app userebbe lo stesso schema di `USE_LDND` desktop (socket verso
   un daemon locale con root) invece di `Esp32SerialSetOps` — l'astrazione del backend esiste già
   nel core, il lavoro è tutto nel daemon.
4. Anche a metà strada: un **dongle USB-C Wi-Fi compatibile con ldnd** collegato al telefono
   (con root, driver Realtek compilati o Termux) sarebbe "niente ESP32" con l'hardware già
   supportato dal protocollo.

## Verdetto pratico

- Oggi, per gli scambi FRLG telefono↔Switch **l'ESP32 è la strada certa** (~10 €, firmware
  pronto, funzionante con console stock).
- La via root è un bel progetto (e la repo è predisposta per un backend alternativo), ma dipende
  dalla chip Wi-Fi e richiede di portare/portare `ldnd` su Android: portala avanti per farti
  esperienza, non come primo obiettivo per *scambiare*.
- Alternativa senza hardware per **altri giochi**: `pokeldn` ha il "LAN mode" per Sword/Shield
  (senza board, via rete); per FRLG serve invece sempre una radio LDN (ESP32 o, in futuro,
  la via root qui sopra).
