#!/bin/sh
# Dice, su Linux, se la scheda Wi-Fi di questo PC puo' far entrare in una stanza LDN.
# Va eseguito come root (serve leggere il driver in uso):  sudo sh host/detect.sh
#
# Verdetto: mac80211 = ok, fullmac = no (il quattro fasi resta nel firmware, come sul telefono).

set -e
echo "=== Interfacce wireless ==="
ip -o link 2>/dev/null | awk -F': ' '{print "  " $2}' | grep -E 'wlan|wlp|wlan[0-9]|wlx' || echo "  (nessuna interfaccia wireless)"

echo
echo "=== Scheda e driver ==="
lspci -nnk 2>/dev/null | grep -A3 -iE 'network|wireless' || true
echo
lsusb 2>/dev/null | grep -iE 'ath|wireless|wlan|realtek|mediatek' || true

echo
echo "=== Verdetto ==="
FOUND=0
for DEV in /sys/class/net/*; do
    NAME=$(basename "$DEV")
    [ -e "$DEV/device" ] || continue
    DRIVER=$(basename "$(readlink -f "$DEV/device/driver" 2>/dev/null)" 2>/dev/null || echo "?")
    [ "$DRIVER" = "?" ] && continue
    case "$DRIVER" in
        iwlwifi)          V="ok   - iwlwifi (mac80211, la scelta migliore)"; FOUND=1 ;;
        mt76*|mt7921*|mt7922*) V="ok   - mt76 (mac80211)"; FOUND=1 ;;
        rtw89*)           V="ok   - rtw89 (mac80211)"; FOUND=1 ;;
        rtw88*)           V="ok   - rtw88 (mac80211)"; FOUND=1 ;;
        ath9k*|ath5k)     V="ok   - ath9k (mac80211, AR9271 = la certezza)"; FOUND=1 ;;
        rt2800usb|rt73usb|zd1211rw) V="ok   - mac80211 softmac"; FOUND=1 ;;
        ath10k*|ath11k*)  V="NO   - fullmac: quattro fasi nel firmware" ;;
        qcacld*|wlan)     V="NO   - qcacld: la radio del telefono" ;;
        brcmfmac*|brcm*|bcma) V="NO   - fullmac Broadcom" ;;
        mac80211_hwsim)   V="?    - radio finta: nessun frame reale" ;;
        *)                V="?    - driver $DRIVER: da verificare" ;;
    esac
    printf '  %-10s %-16s %s\n' "$NAME" "$DRIVER" "$V"
done

echo
if [ "$FOUND" = "1" ]; then
    echo "Almeno una radio e' mac80211: si puo' procedere con host/linux.md."
else
    echo "Nessuna radio mac80211: dongle USB AR9271 prima di insistere."
fi
echo "Riferimento: host/linux.md e host/windows.md"
