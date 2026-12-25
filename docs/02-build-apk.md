# Compilare l'APK

Due strade: **GitHub Actions** (niente da installare) o **locale**.

## Via GitHub Actions (consigliata)

Il workflow `.github/workflows/build-apk.yml` gira ad ogni push e produce l'artefatto
`Switch-Emu-android-apk` con dentro `app-debug.apk` (firmato con la chiave di debug: installabile
directly, e ogni build nuova si aggiorna sopra la precedente).

1. Tab **Actions** → **Build Android APK** → run più recente → **Artifacts** → download.
2. `unzip` e installa l'APK sul telefono.

Per rilanciare a mano: **Actions → Build Android APK → Run workflow**.

## Build locale

Requisiti (come la config upstream):

- JDK 17
- Android SDK: platform 34, build-tools 34, **CMake 3.22.1** (componente SDK, include ninja) e
  **NDK 26.3.11579264**
- Gradle 8.7 (oppure Android Studio, che lo gestisce da solo)

```sh
# 1. scarica anche il submodule mgba/ (mGBA_LDN, tag release_v4.8)
git clone --recurse-submodules <URL repo>
cd Switch-Emu

# 2. compila il core mGBA per il telefono (libmgba.a statico per ABI)
export ANDROID_HOME=/percorso/android-sdk
./scripts/build-core-android.sh arm64-v8a
# per altri ABI: ./scripts/build-core-android.sh arm64-v8a armeabi-v7a x86_64
# e aggiungi gli stessi ABI a ndk.abiFilters in android/app/build.gradle

# 3. APK
cd android
gradle assembleDebug          # oppure "gradle wrapper --gradle-version 8.7" una volta, poi ./gradlew
# risultato: app/build/outputs/apk/debug/app-debug.apk
```

Con Android Studio: apri la cartella `android/` come progetto, esegui `build-core-android.sh`
dal terminale di Studio (passo 2), poi **Build → Build APK**.

## Come funziona la build

1. `scripts/build-core-android.sh` configura mGBA con CMake/Ninja dell'SDK usando il toolchain
   NDK (`-DBUILD_STATIC=ON`, front-end disattivati, `M_CORE_GBA/Gb=ON`, `USE_LDND=OFF`…) e
   produce `android/core/<abi>/libmgba.a` + `include/mgba/flags.h` generato.
2. Gradle/AGP compila il piccolo layer JNI (`android/app/src/main/cpp/core_jni.c`) che linka
   `libmgba.a` — le definizioni nel `CMakeLists.txt` del JNI **devono restare identiche** a quelle
   usate dal core (cambiano i layout delle strutture).
3. L'app Java (`io.switchemu.gba`) usa il core via JNI (emulazione, audio, input) e `UsbLink.java`
   parla con l'ESP32 via porta seriale USB (OTG), passata al backend condiviso `Esp32SerialSetOps`.

## Aggiornare il submodule a una release upstream nuova

```sh
cd mgba
git fetch --tags
git checkout release_v4.9      # il tag che vuoi
cd ..
git add mgba && git commit -m "Aggiorna mGBA_LDN a release_v4.9"
```
