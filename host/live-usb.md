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

Il binario lo costruisce **la CI**, dove il compilatore c'è già e dove i self-test devono comunque
passare. Non serve compilare né sul PC né nel live.

1. GitHub → **Actions** → run più recente del workflow ***Daemon (host + static)*** (quello veloce,
   senza APK) → sezione **Artifacts** → scaricare **`ldndroid-linux-x86_64-static`**
   (zip, ~620 KB); l'APK ha il suo workflow separato, che parte solo a mano;
2. scompattarlo **sullo stick**, che sia FAT32/ext4 non importa, e renderlo eseguibile
   (`chmod +x ldndroid` — su FAT32 non c'è il bit di esecuzione, quindi da lì va lanciato con `sh`
   oppure copiato prima su una partizione Linux);
3. nel live non si compila, non serve `git`, non serve `apt`: si esegue e basta.

Il job stampa anche lo `sha256sum` nel log: dopo aver scaricato, `sha256sum ldndroid` deve
combaciare, così si sa che il file arrivato sullo stick è quello che ha passato i test.

Il binario è **statico** proprio per questo: `ldd` dice `not a dynamic executable`, quindi non
dipende dalla glibc del live, che è quasi sempre più vecchia di quella della CI.

Se un giorno servisse una variante compilata a mano (o senza rete), lo stesso comando funziona in
WSL o in un container: `LDND_STATIC=1 sh scripts/build-ldndroid.sh --host`, poi
`./native/ldndroid/bin/host/ldndroid selftest` deve finire con `== selftest: PASS ==`.

Statico non è un vezzo: le glibc dei live sono spesso più vecchie di quella di Ubuntu in WSL, e un
binario dinamico fallirebbe con `GLIBC_2.xx not found`.

## Sequenza nel live

```sh
# 1. il gestore di rete non deve possedere la scheda
sudo service connman stop        # antiX
pkill wpa_supplicant             # Puppy / altri (se presente)

# 2. tutto in un comando: interfaccia, driver, rfkill, altri proprietari, dominio
#    regolamentare, chiavi, ext features del wiphy e una scansione vera
./ldndroid preflight

# 3. solo se preflight dice che va tutto bene
./ldndroid scan                  # la stanza, quando la console è in ricerca locale
./ldndroid join <bssid> <ssid> <data-key-hex> --channel 11
```

`preflight` è fatto apposta per non scoprire i problemi uno per run. Ogni riga è `[ok]`, `[!]`
(avviso, si può proseguire) o `[no]` (bloccante), e in fondo stampa il comando `join` già con il
nome giusto dell'interfaccia. Controlla, nell'ordine:

| controllo | perché conta |
|---|---|
| interfaccia wireless, cercata da sola | Debian la chiama `wlp1s0`: un `wlan0` inesistente sembrava un guasto della radio |
| driver **in uso**, letto dal symlink di sysfs | `mt7921e`/`rtw89_*` = mac80211; `ath10k`/`qcacld`/`brcmfmac` = fullmac, e lì si smette |
| presenza di `phy80211` | se manca, non è una radio mac80211 |
| versione del kernel | `rtw89` vuole ≥ 5.16 |
| `rfkill` | una radio soft-bloccata fa fallire tutto senza dire perché |
| processi che possiedono la radio | la regola del proprietario unico |
| dominio regolamentare | il canale 11 dev'essere consentito |
| chiavi della console | senza `prod.keys` non si deriva né si decifra un advertisement |
| ext features del wiphy | `--eapol` esiste solo se il driver lo dichiara |
| una **scansione vera** con la cache | driver, firmware, rfkill e proprietario si vedono tutti qui, insieme |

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
