# Host Linux: entrare in una stanza LDN da un PC

Il telefono ha sbattuto contro un muro che non è del nostro codice: il driver Qualcomm
(`qcacld`) rifiuta il `CONNECT` con lo `status 1025`, non consegna i frame EAPOL a userspace e
su Android la radio è di proprietà del framework (`wificond`), che aborta le nostre scansioni.
Un PC con Linux toglie tutti e tre i problemi contemporaneamente, **se la scheda Wi-Fi è del tipo
giusto**. Questo documento serve a stabilire in cinque minuti se lo è.

## 1. La sola cosa che conta: il driver

LDN si entra installando a mano il data key, senza 4-way handshake. Perché funzioni, il driver
deve permettere che **userspace** decida quando l'associazione è completa:

| driver | schede | esito |
|---|---|---|
| `iwlwifi` | Intel 7265, 8265, 9260, 9560, AX200, AX201, AX210 | ✅ prima scelta, è l'ambiente in cui `kinnay/LDN` è nato |
| `mt76` | MediaTek MT7921, MT7922, MT7612 | ✅ mac80211, funziona |
| `rtw88` / `rtw89` | Realtek RTL8822CE/BE, 8852AE/BE | ✅ di solito funziona, firmware un po' permaloso |
| `ath9k_htc` | dongle USB Atheros AR9271 | ✅ la certezza assoluta, 10 € |
| `ath10k` / `ath11k` | Qualcomm QCA6174, QCA988x, QCNFA344A | ❌ 4-way nel firmware, stesso muro del telefono |
| `brcmfmac` | Broadcom BCM43xx di molti portatili economici | ❌ fullmac, 4-way nel firmware |
| `qcacld` | Qualcomm WCN6855/QCA6490 (il telefono) | ❌ `status 1025` |

Regola secca: **fullmac = no, mac80211 = sì**. Un portatile Lenovo IdeaPad Flex 5 esce con
Intel 9560/AX201/AX210 (bene), Realtek RTL8822CE (bene) oppure, in alcune varianti AMD,
Qualcomm QCA6174/344A (male).

### Come si legge la propria scheda

Su Linux:

```sh
lspci -nnk | grep -A3 -i 'network\|wireless'
```

La riga che conta è `Kernel driver in use:`. Su Windows, senza installare nulla:
Gestione dispositivi → Schede di rete.

Se il driver è `ath10k_pci`, `brcmfmac` o non c'è Linux installato su quella scheda, il portatile
non è utilizzabile **così com'è**: un dongle USB AR9271 (`ath9k_htc`, ~10 €) risolve e rende il
problema indipendente dall'hardware del portatile.

## 2. Requisiti software

```sh
sudo apt install build-essential git            # Debian/Ubuntu
# opzionali ma utili per capire cosa fa il driver
sudo apt install iw wireless-tools
```

Il codice è lo stesso del telefono: `native/ldndroid`, compilato con
`scripts/build-ldndroid.sh --host` (produce `native/ldndroid/bin/host/ldndroid`).
Non serve l'NDK, non serve Termux, non serve `su`: su un PC si è già root in senso pieno, ma
buona parte dei comandi `nl80211` richiede `CAP_NET_ADMIN`, quindi si lancia con `sudo`.

## 3. Una sola cosa possiede la radio

È la regola che sul telefono ci ha fatto perdere un pomeriggio: **mai due processi che
gestiscono la stessa interfaccia**. Su un PC il concorrente si chiama NetworkManager e
`wpa_supplicant`.

```sh
# 1) togliere la scheda a NetworkManager (non disabilitare la radio)
nmcli device set wlan0 managed no
sudo systemctl stop wpa_supplicant    # se presente
# 2) verifica: la scheda deve risultare "unmanaged" e non connessa
nmcli device status
```

Per rimettere tutto a posto al contrario: `nmcli device set wlan0 managed yes`.

Al posto di `wlan0` va il nome vero dell'interfaccia (`ip link`, spesso `wlp2s0`); tutti i
comandi di `ldndroid` lo accettano come argomento.

## 4. Prima di provare a entrare: leggere la stanza

```sh
git clone https://github.com/Thecatt6/Switch-Emu && cd Switch-Emu
sh scripts/build-ldndroid.sh --host
sudo ./native/ldndroid/bin/host/ldndroid probe
```

`probe` dice cosa questa scheda sa fare: scansione, `NEW_KEY`, control port. Se qui compare un
"no" sulla installazione delle chiavi, non ha senso andare avanti.

Poi, con la console accesa su *Ricerca locale* in una scena, si legge la stanza:

```sh
sudo ./native/ldndroid/bin/host/ldndroid scan
```

Serve `bssid`, `ssid` (32 caratteri hex: è la stanza, non il nome della scena) e il data key, che
si deriva da `netpass` (vedi [03-guida-scambi.md](03-guida-scambi.md)).

## 5. Entrare

```sh
sudo ./native/ldndroid/bin/host/ldndroid join <bssid> <ssid> <data-key-hex> wlan0 --channel <canale>
```

Criterio di successo, nell'ordine:

1. `join: wiphy: …` — cosa sa fare la scheda (con `iwlwifi` compaiono entrambe le voci);
2. `join: scan: completata (NEW_SCAN_RESULTS)` — la scansione è nostra, nessuno la aborta;
3. `join: cache: ssid="…" privacy=si` — la stanza è in cache con il suo SSID vero;
4. `join: associato a <mac>` — l'associazione è passata, ed è qui che il PC supera il telefono;
5. `join: NEW_KEY indice 0 (host) ok, indice 1 (broadcast) ok` — il data key LDN è installato;
6. `join: frame 0x88b7 …` — il traffico LDN scorre.

Se il punto 4 fallisce, su un PC la diagnosi non è più a tentoni: `dmesg` dirà cosa ha risposto
mac80211, e `iw dev wlan0 link` cosa pensa la scheda.

## 6. Alternativa che evita l'acquisto

Se la scheda del portatile è `ath10k`/`brcmfmac`, non serve cambiare portatile: serve un dongle
USB. AR9271 (802.11n, 2.4 GHz, `ath9k_htc`) è il più collaudato per questo uso e costa meno di
una cena. Va passato alla macchina Linux: nativamente, oppure via USB passthrough se il PC è
virtuale — una macchina virtuale **non** può passare through la scheda PCIe interna, e questo è
l'unico motivo per cui la virtualizzazione va bene solo con il dongle.
