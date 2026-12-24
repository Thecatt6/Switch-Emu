#!/bin/sh
# Test decisivi scsc_wlbt: scan su canale fisso (M2!) + hostapd con log (via host)
# Termux: sudo sh script3.sh   (lascia la stanza Direct della Switch APERTA durante il T5!)

echo "== T2b: 4addr e canale (ultimo tentativo SET_CHANNEL) =="
ip link set p2p0 down
iw dev p2p0 set 4addr off && echo 4ADDR-OFF-OK || echo 4ADDR-GIA-OFF
iw dev p2p0 set type monitor
ip link set p2p0 up
iw dev p2p0 set channel 6 NOHT && echo CANALE-DEV-OK || echo CANALE-DEV-FAIL
ip link set p2p0 down
iw dev p2p0 set type managed && echo p2p0-ripristinata

echo "== T5: scan su canale fisso (Switch con stanza Direct APERTA!) =="
svc wifi enable; sleep 4
echo "-- trigger solo sul canale 6 (2437 MHz), passive --"
iw dev wlan0 scan trigger freq 2437 passive duration 200 && echo TRIGGER-OK || echo TRIGGER-FAIL
sleep 2
echo "-- dump: quante reti? --"
iw dev wlan0 scan dump | grep -c "freq:"
echo "-- cerco 'Nintendo' nel dump --"
iw dev wlan0 scan dump -u | grep -i -B3 -A30 nintendo || echo "Nessun 'Nintendo' nel dump"
echo "-- scan completa su tutti i canali (quante reti) --"
iw dev wlan0 scan trigger && sleep 3
iw dev wlan0 scan dump | grep -c "freq:"
iw dev wlan0 scan dump | head -30

echo "== T6: hostapd con log completo (via HOST) =="
svc wifi disable; sleep 2
cat > /data/local/tmp/ap.conf <<EOF
interface=wlan0
driver=nl80211
ssid=TestLDN
channel=6
hw_mode=g
auth_algs=1
wpa=0
EOF
ip link set wlan0 down
iw dev wlan0 set type ap && echo TYPE-AP-OK || echo TYPE-AP-FAIL
ip link set wlan0 up
su -c 'LD_LIBRARY_PATH=/vendor/lib64:/vendor/lib64/hw /vendor/bin/hw/hostapd -dd /data/local/tmp/ap.conf' >/data/local/tmp/hostapd.log 2>&1 &
sleep 8
echo "-- log hostapd (ultime 25 righe) --"
tail -25 /data/local/tmp/hostapd.log
iw dev wlan0 info
echo "-- >>> CHIEDI A UN ALTRO TELEFONO/PC DI CERCARE LA RETE 'TestLDN' ORA <<< --"
sleep 15
su -c 'pkill hostapd'
ip link set wlan0 down; iw dev wlan0 set type managed; ip link set wlan0 up
svc wifi enable
echo "fatto"
