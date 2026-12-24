# Procedure di scambio (telefono ↔ Switch)

Regole d'oro:

1. **Niente fast-forward** durante la connessione o lo scambio. Se va in errore, la parte colpita
   torna all'ultimo salvataggio (salva **prima** di iniziare).
2. Non usare la **Union Room wireless** (la signora alla finestra di sinistra al piano superiore):
   quella serve ad altre cose. Gli scambi di questa guida avvengono alla **finestra di destra**
   (Wireless Club → **Direct Corner**) e alla **finestra centrale** (scambio con cavo) per Ruby/Zaffiro.
3. Ricorda: anche il gioco sulla **Switch** deve poter scambiare — sblocca la funzione lì come
   chiede la versione Switch.

## Fuoco Rosso / Foglia Verde / Smeraldo (adattatore wireless)

Con firmware ESP32 ≥ 2.1 chiunque dei due può hostare; con firmware più vecchio hosta la Switch.

**Chi hosta (esempio: la Switch):**
1. Nel Centro Pokémon, piano superiore, finestra di destra → **Wireless Club** → **Direct Corner** →
   *Host/Scambio* e scegli il Pokémon da offrire.
2. Sul telefono: stesso percorso → **Direct Corner** → cerca la stanza e unisciti.
3. Scegli il tuo Pokémon, conferma e lascia girare l'animazione: lo scambio avviene quando entrambi
   i lati mostrano la conferma.

Se invece hosti dal telefono (firmware ≥ 2.1): apri prima la stanza dal telefono (Direct Corner →
Host) e poi entra dalla Switch; l'ordine vale solo per chi **apre** la stanza.

**Nota** — non confondere la Direct Corner con la Union Room: se entri nella Union Room la
connessione si comporta diversamente e gli scambi diretti non partono.

## Ruby / Zaffiro (wrapper cavo)

Ruby e Zaffiro non avevano l'adattatore wireless nativo: l'app usa automaticamente il
**cable wrapper** (l'adattatore finge di essere il cavo link). In questa modalità
**solo join**: **la Switch deve hostare**.

1. Sulla Switch: apri la stanza (come host) **prima** di agire dal telefono.
2. Sul telefono (Ruby/Zaffiro): menu ☰ → Wireless adapter → ESP32 (cable wrapper automatico) →
   finestra centrale del Centro Pokémon → *Scambia con cavo* → entra nella stanza della Switch.

## Gen 1 / Gen 2 (Rosso, Blu, Giallo, Oro, Argento, Cristallo)

⚠️ Il supporto GB in mGBA_LDN parla il protocollo **UDS del 3DS**, non LDN: serve un ESP32 con il
firmware **Azahar esp32-uds-bridge** (≥ 1.4) con la chiave AES del tuo 3DS già caricata, e la
controparte è il **Virtual Console su 3DS** (o Azahar su PC), *non* la Switch.
Procedura: hosta lo scambio dal titolo VC **prima** di avviare la ROM GB sul telefono; alla
finestra finale "Attendere…" accetta il trainer sul 3DS; al Trade Colosseum **una sola** parte deve
scegliere l'opzione, non premere a raffica.

## In sintesi

| Gioco | Modalità | Chi può hostare |
|---|---|---|
| FuocoRosso/FogliaVerde/Smeraldo | Adattatore wireless (Direct Corner) | Entrambi (fw ≥ 2.1); altrimenti Switch |
| Ruby/Zaffiro | Cable wrapper (automatico) | Solo la Switch |
| GB Gen 1/2 | UDS (firmware Azahar) | Hosta 3DS/Azahar prima di avviare mGBA |
