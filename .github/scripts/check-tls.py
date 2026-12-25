#!/usr/bin/env python3
"""Verifica l'invariante TLS di bionic arm64: p_align >= 64 e p_vaddr % 64 == 0."""
import struct
import sys

path = sys.argv[1]
d = open(path, "rb").read()
phoff = struct.unpack_from("<Q", d, 32)[0]
phentsize = struct.unpack_from("<H", d, 54)[0]
phnum = struct.unpack_from("<H", d, 56)[0]
found = False
for i in range(phnum):
    off = phoff + i * phentsize
    p_type = struct.unpack_from("<I", d, off)[0]
    if p_type == 7:
        found = True
        vaddr = struct.unpack_from("<Q", d, off + 16)[0]
        memsz = struct.unpack_from("<Q", d, off + 40)[0]
        align = struct.unpack_from("<Q", d, off + 48)[0]
        ok = align >= 64 and (vaddr % 64) == 0
        print(f"PT_TLS: align={align} vaddr%64={vaddr % 64} memsz={memsz} -> {'PASS' if ok else 'FAIL'}")
if not found:
    print("nessun PT_TLS (anchor assente?)")
