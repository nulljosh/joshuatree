#!/usr/bin/env python3
"""26.3.0: an ARM app image packed for kernel8.img: "JTZ1", the raw length and the Adler-32 of the raw bytes (both little
endian u32), then the raw bytes as raw deflate (zlib level 9, wbits -15), as i386's gen_user_bin.py packs its apps.
userapps.S .incbins these; main.c's user_load inflates one straight into the app's own pages and refuses it when the
length or sum is wrong. QuickJS took the Pi's image to 6.6 MB, past the 6 MiB a Pi already in the field can fetch;
packed, the 27 apps and plankc take about half. Usage: appz.py IN.bin OUT.z"""
import struct, sys, zlib
raw = open(sys.argv[1], "rb").read()
c = zlib.compressobj(9, zlib.DEFLATED, -15)
z = c.compress(raw) + c.flush()
open(sys.argv[2], "wb").write(b"JTZ1" + struct.pack("<II", len(raw), zlib.adler32(raw)) + z)
