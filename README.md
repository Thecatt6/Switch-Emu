# Switch-Emu — scambi Pokémon tra telefono (Android) e Switch

Versione **Android** dell'app mostrata nel post di r/PokemonROMhacks che fa scambi di Pokémon
tra l'emulatore GBA sul telefono e **Pokémon Rosso Fuoco/Foglia Verde (e Smeraldo) sulla Switch reale**,
via wireless locale (protocollo LDN della Switch).

L'app iOS originale è closed-source e solo iOS. Questa repo fornisce l'equivalente Android,
basato sul progetto open-source **[mGBA_LDN](https://github.com/Gr3nSkyDragon/mgba_LDN)**
(fork di mGBA con driver Wireless Adapter + backend ESP32), pronto da compilare con un click
tramite GitHub Actions.

> ⚠️ **Serve un ESP32** (consigliato ESP32-S3, ~10 €) collegato al telefono via USB-C OTG:
> è la "radio" che parla il protocollo wireless della Switch. Il root **non serve** per questa via.
> (La via **senza ESP32** con root — `ldndroid`, il Wi-Fi del telefono come radio — è **iniziata**:
> demo e stato in [docs/06-ldn-nativo.md](docs/06-ldn-nativo.md) e `native/ldndroid/`.)

## Cosa c'è nella repo

| Percorso | Contenuto |
|---|---|
| `android/` | L'app Android (front-end + JNI), adattata da `mGBA_LDN`, pacchetto `io.switchemu.gba` |
| `mgba/` | Submodule → `Gr3nSkyDragon/mgba_LDN` pinnato al tag `release_v4.8` (core mGBA con LDN) |
| `native/ldndroid/` | **LDN nativo (sperimentale)**: demone con root che parla il protocollo LDN via Wi-Fi del telefono, senza ESP32 — vedi [docs/06-ldn-nativo.md](docs/06-ldn-nativo.md) |
| `scripts/build-core-android.sh` | Compila il core mGBA per Android (versione POSIX dello script upstream) |
| `scripts/build-ldndroid.sh` | Compila il demone `ldndroid` e lo mette nell'APK come `libldndroid.so` |
| `.github/workflows/build-apk.yml` | Compila l'APK su GitHub Actions ad ogni push |
| `docs/` | Guide in italiano: setup, build, procedure di scambio, via con root |

## Avvio rapido (senza installare nulla sul PC)

1. Vai nella tab **Actions** → workflow **Build Android APK** → il run più recente →
   scarica l'artefatto **`Switch-Emu-android-apk`** (contiene `app-debug.apk`).
2. Copia l'APK sul telefono e installalo (consenti "fonti sconosciute").
3. Flash dell'ESP32 con il firmware **GB-Link Switch LDN** (con le tue `prod.keys`):
   [switch.gblink.io](https://switch.gblink.io/?from=gblink-launcher) o
   [GB-Link-Switch-LDN](https://github.com/GB-Link/GB-Link-Switch-LDN). Guida: [docs/01-guida-rapida.md](docs/01-guida-rapida.md).
4. Su Switch e telefono segui la procedura di scambio: [docs/03-guida-scambi.md](docs/03-guida-scambi.md).

## Compilare da soli

Vedi [docs/02-build-apk.md](docs/02-build-apk.md) — via GitHub Actions (consigliata) o in locale
(JDK 17, Android SDK 34 + build-tools 34, NDK 26.3.11579264, CMake 3.22.1, Gradle 8.7):

```sh
git clone --recurse-submodules <questa repo>
./scripts/build-core-android.sh arm64-v8a
cd android && gradle assembleDebug   # oppure apri android/ in Android Studio
```

## Note importanti

- **Non usare il fast-forward durante uno scambio**: romperebbe la comunicazione (il gioco però
  torna all'ultimo salvataggio).
- Le ROM e le save stanno in `/Internal storage/mGBA/ROMs` e `/Saves` (se concesso l'accesso
  completo allo storage). L'app registra il traffico del wireless adapter: "Save diagnostic log"
  lo salva in Downloads per il debug.
- Ruby/Zaffiro: solo *join* (la Switch deve hostare). FuocoRosso/FogliaVerde/Smeraldo: con firmware
  ESP32 ≥ 2.1 può hostare o entrambi.
- **Legale**: usa ROM e `prod.keys` estratti solo dai tuoi giochi/console. La repo non include né linka ROM o chiavi.

## Crediti e licenze

- [mGBA](https://mgba.io) — emulatore (MPL-2.0), © Jeffrey Pfau e contributori.
- [mGBA_LDN](https://github.com/Gr3nSkyDragon/mgba_LDN) di Gr3nSkyDragon — il driver Wireless
  Adapter, il backend ESP32 e l'app Android da cui deriva questa (`src/platform/android-ldn`).
- [GB-Link Switch LDN](https://github.com/GB-Link/GB-Link-Switch-LDN) — firmware ESP32 che parla LDN.
- Ispirazione e contesto: il post su r/PokemonROMhacks (app iOS gbadesuyo) e
  [pokeldn](https://github.com/Decryptu/pokeldn) di Decryptu.

Il codice derivato da mGBA/mGBA_LDN resta sotto **MPL-2.0** (vedi `LICENSE`).
