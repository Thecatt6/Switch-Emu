package io.switchemu.gba;

/**
 * The Java half of the Esp32SerialOps seam (core_jni.c): whatever the native ESP32 backend can
 * talk through. UsbLink is the USB serial link to a real board; DaemonLink is the ldndroid root
 * daemon over a local socket. The backend calls read/write/present from its own I/O thread:
 * read is non-blocking (bytes available now, 0 if none, -1 if the link failed).
 */
interface SerialLink {
    int read(byte[] buffer);

    boolean write(byte[] buffer, int length);

    boolean present();
}
