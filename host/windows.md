# Windows resta, Linux serve solo alla radio

Windows non è un problema: serve **una macchina Linux che veda la scheda Wi-Fi**, e quella
macchina può convivere con Windows in tre modi. Nessuno dei tre tocca l'installazione di Windows
se non lo si vuole.

## Le tre strade

| strada | Windows | scheda Wi-Fi interna | dongle USB | rischio |
|---|---|---|---|---|
| **dual boot** (partizione dedicata) | intatto nella sua partizione | ✅ usabile | ✅ | bisogna ridurre la partizione di Windows |
| **live USB** (niente installato) | intatto | ✅ usabile | ✅ | nessuno, ma `apt install` va rifatto a ogni avvio |
| **macchina virtuale** | intatto | ❌ una VM non passa through una scheda PCIe | ✅ | nessuno |

La VM è la strada comoda **solo con un dongle USB in passthrough** (VirtualBox e VMware lo fanno;
Hyper-V no).

## WSL non è una quarta strada

WSL2 è una macchina virtuale leggera: non fa passthrough di dispositivi PCIe, quindi **la scheda
Wi-Fi interna non esiste proprio** dal lato Linux. Nessuna modalità di rete la cambia: la
"networking mode mirrored" di Windows 11 inoltra gli indirizzi IP, non il controllo della radio;
dal lato WSL non c'è nessun `phy` da dare a `nl80211`, e `iw dev` risponde semplicemente che
`nl80211` non c'è.

Un **dongle USB** invece si può passare con `usbipd-win` (`usbipd bind` + `usbipd attach --wsl`),
ma questo riporta il problema al punto di partenza: serve comprare il dongle, e spesso serve anche
un kernel WSL ricompilato perché la pila wireless (`cfg80211`/`mac80211` e il driver del dongle)
non è garantita nel kernel predefinito. Se il dongle c'è, tanto vale usarlo da Windows con `ldnd`
o da un Linux vero: WSL aggiunge solo un livello.

### A cosa serve WSL, allora

A due cose utili e oneste:

- **costruire e provare il nostro codice** su un PC Windows senza dual boot
  (`sh scripts/build-ldndroid.sh --host`, self-test compresi);
- **esercitare la logica del demone senza radio** con `mac80211_hwsim`, che crea radio simulate
  dentro il kernel: `modprobe mac80211_hwsim radios=2`, poi due interfacce che si vedono fra loro.
  Non arriva nessuna Switch, ma i percorsi di associazione, installazione chiavi e control port si
  possono far girare davvero — è così che si testa `join` prima di avere l'hardware giusto.

Consiglio pratico: **live USB** per la prima prova (dieci minuti, zero rischi, dice subito se la
scheda interna va bene), poi dual boot o VM + dongle per il lavoro continuato.

## Un processore AMD non è un problema

Il processore non c'entra nulla con LDN. C'entra il **venditore della scheda Wi-Fi**, e su un
portatile AMD tipicamente si trovano:

| scheda | driver Linux | verdetto |
|---|---|---|
| MediaTek MT7921 / MT7922 | `mt76` | ✅ |
| Realtek RTL8852AE / BE | `rtw89` (kernel ≥ 5.16, quindi Ubuntu 22.04 o successivo) | ✅ |
| Realtek RTL8822CE | `rtw88` | ✅ |
| Qualcomm QCA6174 / QCNFA344A | `ath10k` | ❌ quattro fasi nel firmware |
| Qualcomm WCN6855 / FastConnect | `qcacld` | ❌ è la stessa radio del telefono |
| Broadcom BCM43xx | `brcmfmac` | ❌ |

## Come si legge la scheda, da Windows

Un blocco, in PowerShell **senza** privilegi di amministratore:

```powershell
Get-NetAdapter -Physical |
  Where-Object { $_.PhysicalMediaType -match '802.11|Wireless' } |
  Format-List Name, InterfaceDescription, DriverProvider, DriverVersion
```

Se non esce nulla (alcune build non espongono `PhysicalMediaType`), la variante che funziona
sempre:

```powershell
netsh wlan show drivers
```

Lo stesso è in [`detect.ps1`](detect.ps1), con la tabella dei verdetti stampata insieme al
risultato.

Quello che serve sapere è una riga sola: **`InterfaceDescription`** (o la riga `Driver` di
`netsh`). Da lì si capisce se la scheda è mac80211 o fullmac.

## Se la scheda è fullmac: il dongle

Un dongle USB **AR9271** (`ath9k_htc`, 802.11n 2.4 GHz) costa intorno ai 10 € e toglie il
problema per sempre, indipendente dal PC:

- `ALFA AWUS036NHA` è AR9271 dichiarato;
- `TP-Link TL-WN722N` è AR9271 **solo nella versione 1**: le v2 e v3 sono Realtek e non vanno
  comprate per questo scopo;
- in generale, prima di comprare, si verifica che il chip sia `AR9271` (a volte scritto
  `Atheros AR9271`), non il nome commerciale.

Serve anche il 2.4 GHz e la possibilità di scegliere il canale: LDN vive lì, e il dongle la
rispetta.

## Cosa fare quando la scheda è nota

1. avviare Linux (live USB, dual boot o VM col dongle);
2. eseguire [`detect.sh`](detect.sh) — conferma il driver in uso;
3. seguire [`linux.md`](linux.md) da «Requisiti software» in poi.

Se il passo 2 dice `ath10k_pci`, `brcmfmac` o `qcacld`, ci si ferma lì e si prende il dongle:
insistere con un fullmac ripete esattamente il muro del telefono.
