# Licenza di ldndroid

Il demone `ldndroid` (questa directory) include codice **derivato** da
[GB-Link/GB-Link-Switch-LDN](https://github.com/GB-Link/GB-Link-Switch-LDN)
(`firmware/common/ldn_wire.c`, licenza **GNU AGPL-3.0**): deve quindi essere distribuito, nella
sua interezza, sotto **GNU AGPL-3.0**.

Le parti originali scritte per Switch-Emu (`main.c`, `dispatch.c`, `transport.c`, `wifi_probe.c`)
sono comunque rilasciate AGPL-3.0 nell'ambito del demone, per semplicità; il resto della repo
Switch-Emu (app Android, core mGBA e derivati) resta sotto **MPL-2.0** e non fa parte di questa
directory.

## Componenti AGPL-3.0

- [GB-Link/GB-Link-Switch-LDN](https://github.com/GB-Link/GB-Link-Switch-LDN) — firmware per
  ESP32/RP2040 che parla il protocollo LDN della Switch; origine di `ldn_wire.c` (e futuro punto
  di riferimento per il port dello stato LDN).
- [mGBA_LDN](https://github.com/Gr3nSkyDragon/mgba_LDN) e [mGBA](https://mgba.io) — MPL-2.0
  (fuori da questa directory).

Una copia del testo AGPL-3.0 è disponibile su https://www.gnu.org/licenses/agpl-3.0.txt
(le repo AGPL di riferimento lo includono integralmente; il testo non è duplicato qui per
errore voluto di dimensioni — vedi `https://www.gnu.org/licenses/`).

Nota operativa: le chiavi (`prod.keys`) **non** fanno parte del programma e non vengono
compilate né incluse nei binari; restano nel dispositivo dell'utente.
