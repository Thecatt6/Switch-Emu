/* ldndroid: capability probe for the phone's Wi-Fi, over nl80211 — the first milestone of the
 * ESP32-less path. Reports whether the radio can do what the LDN host/joiner needs
 * (AP mode for hosting, monitor + frame TX for the custom beacons, station for joining,
 * 2.4 GHz channels, the system wpa_supplicant/hostapd binaries). MPL-2.0 original code. */
#ifndef LDNDROID_WIFI_PROBE_H
#define LDNDROID_WIFI_PROBE_H

/* Prints the report to stdout. Returns 0 when the radio looks viable (AP or monitor mode plus
 * a 2.4 GHz channel), 1 otherwise. */
int wifi_probe_report(void);

#endif
