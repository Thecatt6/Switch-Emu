#!/bin/sh
# Sequenza diagnostica scsc_wlbt (Galaxy A53): canale/roc/offchannel/AP
# Eseguire in Termux con: sudo sh script2.sh
echo "== T0 ripristino p2p0 =="
ip link set p2p0 down 2>/dev/null
iw dev p2p0 set type station && echo OK-retype || echo FAIL-retype
ip link set p2p0 up 2>/dev/null
iw dev p2p0 info

echo "== T2 canale (radio silenziosa) =="
svc wifi disable; sleep 2
ip link set wlan0 down 2>/dev/null
ip link set p2p0 down
iw dev p2p0 set type monitor
ip link set p2p0 up
echo "-- prova 1: dev set channel (NOHT richiesto da alcuni driver) --"
iw dev p2p0 set channel 6 NOHT && echo CANALE-DEV-OK || echo CANALE-DEV-FAIL
echo "-- prova 2: phy set freq --"
iw phy phy0 set freq 2437 && echo CANALE-PHY-OK || echo CANALE-PHY-FAIL
echo "-- prova 3: dev set freq --"
iw dev p2p0 set freq 2437 && echo CANALE-DEVFREQ-OK || echo CANALE-DEVFREQ-FAIL
iw dev | sed -n '/p2p0/,+4p'
echo "-- cattura 6 s sul canale scelto (beacon contati a mano) --"
tcpdump -i p2p0 -c 20 -nn 2>/dev/null || timeout 6 tcpdump -i p2p0 -nn 2>/dev/null | head -20 || echo "(tcpdump non installato: pkg install tcpdump)"
ip link set p2p0 down
iw dev p2p0 set type station && echo RIPRISTINO-p2p0-OK || echo RIPRISTINO-FAIL
ip link set wlan0 up 2>/dev/null
svc wifi enable

echo "== T3 roc/offchannel (Wi-Fi acceso) =="
sleep 3
ip link set wlan0 up 2>/dev/null
iw dev wlan0 roc freq 2437 300 && echo ROC-OK || echo ROC-FAIL
iw dev wlan0 offchannel 2437 300 && echo OFFCHANNEL-OK || echo OFFCHANNEL-FAIL
iw dev wlan0 info

echo "== T4 AP via hostapd (config via file, via su sh) =="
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
cat /data/local/tmp/ap.conf
# la via file: env dentro il comando, sudo -c per il PATH
su -c 'LD_LIBRARY_PATH=/vendor/lib64:/vendor/lib64/hw /vendor/bin/hw/hostapd /data/local/tmp/ap.conf' &
sleep 6
iw dev wlan0 info
iw dev | grep -A3 wlan0
echo "-- se sopra appare 'type AP' o il beacon TestLDN e' visibile da altri dispositivi, la via host e' aperta --"
kill %1 2>/dev/null
svc wifi enable
