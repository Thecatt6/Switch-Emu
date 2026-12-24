package io.switchemu.gba;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.Socket;

/**
 * The Android half of the Esp32SerialOps seam for the "LDN nativo (root)" adapter mode: spawns
 * the ldndroid daemon with root (su) and talks to it over TCP loopback. The daemon impersonates
 * the GB-Link ESP32 board (the same documented serial protocol), so the native ESP32 backend
 * can't tell the difference; read/write/present are called from the backend's own I/O thread,
 * exactly like UsbLink.
 */
final class DaemonLink implements SerialLink {
    /** The port the daemon listens on; must match scripts/build-ldndroid.sh's default and the docs. */
    static final int DEFAULT_PORT = 54242;

    private final UsbLink.Logger logger;
    private final String daemonPath;
    private final int port;
    private Process process;
    private Socket socket;
    private InputStream in;
    private OutputStream out;
    private volatile boolean open;

    DaemonLink(UsbLink.Logger logger, String daemonPath, int port) {
        this.logger = logger;
        this.daemonPath = daemonPath;
        this.port = port;
    }

    /** Starts the daemon via su and connects. Blocks up to a few seconds: worker thread only. */
    public synchronized boolean open() {
        close();
        try {
            ProcessBuilder builder = new ProcessBuilder("su", "-c", daemonPath + " serve --port " + port);
            process = builder.start();
            for (int attempt = 0; attempt < 40 && socket == null; ++attempt) {
                if (process.isAlive() == false) {
                    logger.log("Il demone ldndroid è terminato subito: l'app ha il permesso root (su)?");
                    close();
                    return false;
                }
                try {
                    socket = new Socket(InetAddress.getByName("127.0.0.1"), port);
                } catch (IOException notUpYet) {
                    try {
                        Thread.sleep(250);
                    } catch (InterruptedException e) {
                        Thread.currentThread().interrupt();
                        break;
                    }
                }
            }
            if (socket == null) {
                logger.log("Il demone ldndroid non risponde sulla porta " + port);
                close();
                return false;
            }
            socket.setTcpNoDelay(true); // the trade is latency-sensitive, like the USB link
            in = socket.getInputStream();
            out = socket.getOutputStream();
            open = true;
            return true;
        } catch (IOException e) {
            logger.log("Demone LDN non avviato: " + e.getMessage());
            close();
            return false;
        }
    }

    public synchronized void close() {
        open = false;
        if (socket != null) {
            try {
                socket.close();
            } catch (IOException ignored) {
            }
            socket = null;
            in = null;
            out = null;
        }
        if (process != null) {
            process.destroyForcibly();
            process = null;
        }
    }

    public boolean isOpen() {
        return open && process != null && process.isAlive();
    }

    /** Non-blocking: bytes available now (0 if none) or -1 when the link failed. */
    @Override
    public synchronized int read(byte[] buffer) {
        if (!isOpen() || in == null) {
            return -1;
        }
        try {
            int available = in.available();
            if (available <= 0) {
                return 0;
            }
            int got = in.read(buffer, 0, Math.min(available, buffer.length));
            if (got <= 0) {
                open = false;
            }
            return got;
        } catch (IOException e) {
            open = false;
            return -1;
        }
    }

    @Override
    public synchronized boolean write(byte[] buffer, int length) {
        if (!isOpen() || out == null) {
            return false;
        }
        try {
            out.write(buffer, 0, length);
            out.flush();
            return true;
        } catch (IOException e) {
            open = false;
            return false;
        }
    }

    @Override
    public synchronized boolean present() {
        return isOpen();
    }
}
