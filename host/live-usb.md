# Live USB: quale distro, e come non dover compilare niente all'avvio

La distro conta meno del **kernel + firmware** che porta: il nostro problema vive lì. Un live che
parte in 20 secondi ma non ha il firmware della scheda è un live che ci fa perdere la serata.

## Le tre candidate, senza romanticismo

| distro | base / init | ISO tipica | firmware Wi-Fi | compilatore a bordo | verdetto |
|---|---|---|---|---|---|
| **antiX** | Debian stable, sysvinit, `connman` | ~700 MB (base) – 1.7 GB (full) | ampio, pacchetti Debian standard | `apt install build-essential git` | ✅ **prima scelta**: è Debian, quindi hardware e firmware sono quelli che il kernel Debian supporta; senza systemd fermare il gestore di rete è una riga |
| **Puppy** (BookwormPup64) | Debian Bookworm, root di default | ~600 MB | buono | modulo `devx` | ✅ buon compromesso: parte come root, salvataggio su file sullo stick |
| **Tiny Core** (CorePlus) | Tiny Core, estensioni `.tcz` | ~250 MB | a moduli separati (`wifi.tcz`, `firmware-*.tcz`) | `compiletc.tcz` | ⚠️ bellissimo e velocissimo, ma la parte che ci serve è **tutta da montare a mano**: è lì che si concentra il rischio |

Consiglio: **antiX live con persistenza**, oppure Puppy se lo stick è piccolo. Tiny Core va bene se
ti diverti a montare moduli, non come primo tentativo.

## Il trucco che toglie la compilazione dal live

Su questo PC Windows c'è **WSL**, che compila benissimo anche se non può toccare la radio. Quindi:

1. in WSL (Ubuntu), si compila **statico**:

```sh
git clone https://github.com/Thecatt6/Switch-Emu && cd Switch-Emu
LDND_STATIC=1 sh scripts/build-ldndroid.sh --host
ldd native/ldndroid/bin/host/ldndroid   # deve dire "not a dynamic executable"
./native/ldndroid/bin/host/ldndroid selftest   # deve finire con "== selftest: PASS =="
```

2. il binario (`~1.3 MB`) si copia sullo stick, che sia FAT32/ext4 non importa:
3. nel live non si compila, non serve `git`, non serve `apt`: si esegue e basta.

Statico non è un vezzo: le glibc dei live sono spesso più vecchie di quella di Ubuntu in WSL, e un
binario dinamico fallirebbe con `GLIBC_2.xx not found`.

## Sequenza nel live

```sh
# 1. il gestore di rete non deve possedere la scheda
sudo service connman stop        # antiX
pkill wpa_supplicant             # Puppy / altri (se presente)
rfkill list                      # se la radio è soft-bloccata: rfkill unblock all

# 2. come si chiama l'interfaccia, e la radio c'è davvero?
ip -br link
iw dev                           # deve elencare un phy e l'interfaccia

# 3. il momento della verità
sh host/detect.sh                # verdetto sul driver in uso
./ldndroid probe                 # scansione, NEW_KEY, control port
./ldndroid scan                  # la stanza, quando la console è in ricerca locale
./ldndroid join <bssid> <ssid> <data-key-hex> wlan0 --channel 11
```

Se `iw dev` non mostra niente, o `detect.sh` non trova nessuna interfaccia wireless, il problema
non è nostro: manca il driver o il **firmware**. Si guarda così:

```sh
dmesg | grep -iE "firmware|iwlwifi|mt79|rtw|ath"
```

`firmware: failed to load iwlwifi-*.ucode`, `Direct firmware load ... failed`, `rtw_8822ce:
Firmware download failed`: si installa il pacchetto giusto (`firmware-iwlwifi`,
`firmware-mediatek`, `firmware-realtek`, `firmware-misc-nonfree`) — su antiX/Puppy c'è nei repo,
su Tiny Core è un modulo a parte. **Questo è il motivo per cui la scelta della distro è, in
pratica, la scelta della copertura firmware.**

## Regola della casa, anche qui

Un solo proprietario della radio: fermato `connman`/`NetworkManager`/`wpa_supplicant`, la scheda è
nostra e nessuno la tocca. Non si "riavvia la rete" dal desktop mentre `join` gira: si rifà da capo
il comando, non si aggiunge un secondo padrone.
