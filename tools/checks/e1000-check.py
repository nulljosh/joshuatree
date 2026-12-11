#!/usr/bin/env python3
"""Intel e1000 wired Ethernet (drivers/e1000.c, 21.2.0): the i386 kernel boots on QEMU with only an e1000 card
(-net nic,model=e1000, the 82540EM), finds it ("net: e1000 card" on serial), takes a DHCP lease through it and makes
httpstress-check.py's 72 sequential ring-3 GETs, every one answered, the heap steady. Without the driver the kernel
finds no card and the face never loads.
22.1.0: and in under 45 s. net_init runs before every fetch; when it reset the card each time, QEMU's e1000 took no frame
for a second after the RCTL write, so the run took 86 s here and 100 s in CI, where one GET timed out. Discriminating:
take the `if (io) return 1;` out of e1000_init and this fails on time.
Usage: tools/checks/e1000-check.py   (from the repo root)
"""
import os, subprocess, sys, time
here = os.path.dirname(os.path.abspath(__file__))
t0 = time.time()
r = subprocess.run([sys.executable, os.path.join(here, "httpstress-check.py")], env=dict(os.environ, NIC="e1000"), capture_output=True, text=True)
out = (r.stdout + r.stderr).strip()
print("\n".join("  " + l for l in out.splitlines() if not l.startswith(("PASS", "FAIL"))))
for l in out.splitlines():
    if l.startswith("FAIL"): print(l)
if r.returncode: sys.exit(1)
took = time.time() - t0
if took > 45: print("FAIL: the 72 GETs took %d s (about 12 here): something waits a second per fetch again" % took); sys.exit(1)
print("PASS: the e1000 card carries DHCP and 72 sequential ring-3 GETs, every one answered, in %d s" % took)
