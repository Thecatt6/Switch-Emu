# ldndroid — demone LDN nativo (senza ESP32, con root)

Il "punto 2" del piano (vedi `docs/04-root-wifi.md` e `docs/06-ldn-nativo.md`): un demone che gira
sul telefono Android con **root** e fa ciò che farebbe l'ESP32 di GB-Link, usando la radio Wi-Fi
del telefono invece di una board esterna.

## Come si inserisce

```
┌───────────────────────────────────────────────────────┐
│ Switch-Emu app (io.switchemu.gba)                     │
│   core mGBA + driver Wireless Adapter (LDN)           │
│     └─ Esp32SerialSetOps  ← core_jni.c (JNI bridge)   │
│          └─ DaemonLink.java  (socket TCP su loopback) │
└──────────────────┬────────────────────────────────────┘
                   │ protocollo seriale GB-Link (COBS,
                   │ comandi testuali LDN_*, payload UDP)
┌──────────────────┴────────────────────────────────────┐
│ ldndroid (questo demone, root)                        │
│   ldn_wire.c     front-end protocollo (da GB-Link)    │
│   dispatch.c     comandi LDN_*                        │
│   wifi_probe.c   sonda capacità nl80211               │
│   wifi.c         livello radio (in costruzione)       │
└──────────────────┬────────────────────────────────────┘
                   │ nl80211 / hostapd / wpa_supplicant
┌──────────────────┴────────────────────────────────────┐
│ Wi-Fi del telefono  ←→  Switch (stock, Rosso Fuoco)   │
└───────────────────────────────────────────────────────┘
```

Il punto chiave: il demone **impersona la board ESP32** per l'emulatore — stesso protocollo seriale
documentato (frame COBS + comandi `LDN_*`), quindi il core mGBA e l'app restano invariati. Il
lavoro nuovo è tutto nel lato radio: vedere `docs/06-ldn-nativo.md` per la mappatura
esp_wifi → nl80211/hostapd/wpa_supplicant e lo stato di avanzamento.

## Uso

```sh
# come root su Android (l'app lo avvia da sola con "su"); probe funziona anche da PC Linux:
./ldndroid probe                 # verifica se il telefono è compatibile (fisici, modalità, canali, binari)
./ldndroid serve --port 54242    # aspetta l'app su 127.0.0.1 (default 54242)
```

## Licenze e provenienza

- `ldn_wire.c/.h` è **derivato** da `GB-Link/GB-Link-Switch-LDN` (`firmware/common/ldn_wire.c`,
  adattato al trasporto socket): **AGPL-3.0**, attribuzione in `LICENSE.md`. Ogni modifica è
  segnalata con un commento `/* ldndroid: ... */`.
- Il resto (`main.c`, `dispatch.c`, `transport.c`, `wifi_probe.c`) è codice nostro, MPL-2.0 come
  il resto della repo, ma **l'insieme del demone è distribuito sotto AGPL-3.0** per coerenza col
  codice derivato (vedi `LICENSE.md`).
- Il protocollo seriale lato mGBA (`mgba/src/gba/sio/esp32/esp32-wire.h`) è MPL-2.0 e usato solo
  come specifica documentata.
