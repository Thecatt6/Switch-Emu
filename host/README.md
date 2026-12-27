# `host/`: il percorso PC, separato da quello Android

Questa directory contiene **tutto e solo** il lavoro che riguarda il PC. Il percorso Android
(`android/`, `native/ldndroid`, `scripts/build-phone.sh`) è indipendente e continua per conto suo:
i due non si toccano.

| file | cosa contiene |
|---|---|
| [`linux.md`](linux.md) | come entrare in una stanza LDN da un PC Linux: tabella dei driver, proprietario unico della radio, lettura dell'output di `join` |
| [`windows.md`](windows.md) | come tenere Windows sul portatile e avere comunque Linux per la radio (dual boot, live USB, VM con dongle USB) |
| [`detect.ps1`](detect.ps1) | da eseguire su Windows: dice la scheda Wi-Fi e quindi se serve un dongle |
| [`windows-native.md`](windows-native.md) | LDN su Windows senza Linux: perché `nl80211` non si porta, come funziona `ldnd` (LKL + WinUSB) e il suo protocollo v7 su named pipe |
| [`live-usb.md`](live-usb.md) | quale live (antiX, Puppy, Tiny Core), perché il firmware decide, e come arrivare al boot senza dover compilare niente |
| [`mgba-linux.md`](mgba-linux.md) | mGBA su Windows è previsto dal fork: il collo di bottiglia è la radio. La via gratis è tutta Linux, con la seam seriale da completare |
| [`phone-pc-bridge.md`](phone-pc-bridge.md) | radio sul PC, emulatore sul telefono, cavo USB e `adb reverse`: il piano senza comprare nulla, con i due pezzi che mancano |
| [`detect.sh`](detect.sh) | da eseguire su Linux (o su una live USB): la stessa risposta, con il driver in uso |

## Le macchine in gioco

| macchina | scheda | driver Linux | verdetto |
|---|---|---|---|
| **IdeaPad 14ABR8** (AMD Barcelo-R) | MediaTek **MT7921** (PCI `14c3:7961`) nelle unità documentate; Realtek **RTL8852BE** in alcune | `mt7921e` → `mt76`, oppure `rtw89` | ✅ **è questa la macchina da usare**: entrambe le schede possibili sono mac80211, quindi nessun acquisto. Serve kernel ≥ 5.16 per `rtw89` (Debian 12 ne ha 6.1) |
| Lenovo Yoga 920 13IKB (80Y7) | Atheros/Qualcomm **QCA6174** nelle unità recensite; alcune configurazioni hanno Intel 8265 | `ath10k_pci` (fullmac) oppure `iwlwifi` | ❌ nel caso QCA6174: quattro fasi nel firmware, come il telefono |

L'MT7921 è stato visto in esercizio con `driver: mt7921e` su un probe Linux della stessa macchina
(HW probe `d11250217c`, kernel 6.5). Le famiglie `IKB` (Kaby Lake, 2017-18) sono invece un testa o
croce: la stessa sigla esce con Intel 3165/8265 (`iwlwifi`, ✅) o con Qualcomm QCA9377/QCA6174
(`ath10k`, ❌) — quindi il modello, da solo, lì non basta.

Nota firmware: MediaTek sta in `firmware-misc-nonfree`, Realtek in `firmware-realtek`; se manca,
`dmesg` dirà `Direct firmware load for mediatek/WIFI_MT7921... failed` oppure
`rtw_8822be: Firmware download failed`.

## Perché è una directory separata

Perché il percorso PC nasce da una conclusione sul percorso Android: il telefono rifiuta il
`CONNECT` con lo `status 1025` (driver Qualcomm `qcacld`, quattro fasi dentro il firmware) e su
Android il framework possiede la radio. Il PC non è una variante del telefono, è un host diverso,
con strumenti diversi (`iw`, `dmesg`, `mac80211`) e una sola regola in comune: **un solo processo
possiede l'interfaccia**.

## Spostare questo lavoro su un branch suo

Tutto il percorso PC è qui dentro apposta. Per portarlo su un branch dedicato, dal proprio clone:

```sh
git switch -c pc-host
git checkout arena/07c80d1f-switch-emu -- host
git commit -m "host: percorso PC separato da quello Android"
git push -u origin pc-host
```

Da quel momento il branch `pc-host` vive di vita propria e il branch Android non lo tocca più.
Se in futuro un file del percorso PC serve anche ad Android, va copiato, non spostato: la
separazione deve restare tale.
