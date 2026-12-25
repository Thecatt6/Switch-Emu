#!/usr/bin/env python3
"""Bionic (Android 10+): PT_TLS p_align deve essere >= 64 su arm64.
Riscrive p_align a 64 se il segmento esiste ed e' sotto-allineato.
Con -femulated-tls il binario non ha PT_TLS e lo script non fa nulla."""
import struct
import sys

path = sys.argv[1]
with open(path, "r+b") as f:
    d = f.read()
    if d[:4] != b"\x7fELF":
        print("not ELF, skip")
        raise SystemExit(0)
    if d[4] != 2:
        print("not ELF64, skip")
        raise SystemExit(0)
    phoff = struct.unpack_from("<Q", d, 32)[0]
    phentsize = struct.unpack_from("<H", d, 54)[0]
    phnum = struct.unpack_from("<H", d, 56)[0]
    patched = 0
    for i in range(phnum):
        off = phoff + i * phentsize
        p_type = struct.unpack_from("<I", d, off)[0]
        if p_type == 7:  # PT_TLS
            p_align = struct.unpack_from("<Q", d, off + 48)[0]  # p_align @ +48
            if p_align < 64:
                f.seek(off + 48)
                f.write(struct.pack("<Q", 64))
                patched += 1
                print(f"PT_TLS p_align {p_align} -> 64 (patched)")
    print("PT_TLS patched:", patched)
