#!/usr/bin/env python3
"""Bionic (Android 10+): PT_TLS p_align deve essere >= 64 su arm64 E con
layout coerente (skew). Il crtbegin_static.o del NDK contiene una .tdata
VUOTA che genera un PT_TLS degenere rifiutato dal linker bionic.
Strategia:
- PT_TLS vuoto (p_memsz == 0) -> rimosso (p_type = PT_NULL), e' sicuro:
  nessun dato, nessuna rilocazione hardware-TLS (tutto in TLS emulato).
- PT_TLS con dati e p_align < 64 -> p_align corretto a 64.
Con -femulated-tls il caso con dati non dovrebbe mai verificarsi."""
import struct
import sys

path = sys.argv[1]
with open(path, "r+b") as f:
    d = f.read()
    if d[:4] != b"\x7fELF" or d[4] != 2:
        print("not ELF64, skip")
        raise SystemExit(0)
    phoff = struct.unpack_from("<Q", d, 32)[0]
    phentsize = struct.unpack_from("<H", d, 54)[0]
    phnum = struct.unpack_from("<H", d, 56)[0]
    for i in range(phnum):
        off = phoff + i * phentsize
        p_type = struct.unpack_from("<I", d, off)[0]
        if p_type != 7:  # PT_TLS
            continue
        p_memsz = struct.unpack_from("<Q", d, off + 40)[0]
        p_align = struct.unpack_from("<Q", d, off + 48)[0]
        if p_memsz == 0:
            f.seek(off)
            f.write(struct.pack("<I", 0))  # PT_TLS -> PT_NULL
            print(f"PT_TLS vuoto (memsz=0, align={p_align}) -> PT_NULL: rimosso")
        elif p_align < 64:
            f.seek(off + 48)
            f.write(struct.pack("<Q", 64))
            print(f"PT_TLS p_align {p_align} -> 64 (memsz={p_memsz})")
        else:
            print(f"PT_TLS ok: align={p_align} memsz={p_memsz}")
