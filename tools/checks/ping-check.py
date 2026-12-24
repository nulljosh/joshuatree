#!/usr/bin/env python3
"""13.8.0, ping on the Pi (drivers/net.c net_ping). QEMU's user network answers an echo to its own gateway, 10.0.2.2, so the
reply is real ICMP from outside the kernel.
`ping 10.0.2.2` in the Terminal says three replies. And `ping 10.0.2.77`, where nothing answers,
says no reply, so a kernel that always claims success fails.
30.35.0, traceroute: QEMU's network has no routers in it, so the real drivers/net.c is first built for this machine over a
pretend card with routers behind it: one that answers, one that never does, one that says unreachable, and errors about
somebody else's packet or cut short, which must be ignored. Then `traceroute 10.0.2.2` on the Pi, one hop.
The QEMU half skips (exit 0) with no aarch64 QEMU.
"""
import json, os, re, shutil, socket, subprocess, sys, tempfile, time
from freeport import free_port

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
os.chdir(ROOT)
tmp = tempfile.mkdtemp()
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-400:]))
    if not ok: fails.append(name)

HOST = r"""
#include <stdio.h>
#include <string.h>
typedef unsigned char u8;
extern int net_nodhcp;
int net_init(unsigned ip);
int net_ping(unsigned ip, unsigned seq, unsigned wait, unsigned *rtt);
void net_traceroute(unsigned ip, void (*out)(const char *));
static const u8 mac[6] = {2, 0, 0, 0, 0, 1}, gw[6] = {2, 0, 0, 0, 0, 2};
static u8 q[8][128]; static unsigned qlen[8], qin, qout;
unsigned ticks(void) { static unsigned n; return n++ / 50; }
void serial_puts(const char *s) { (void)s; }
int nic_init(void) { return 1; }
void nic_mac(u8 m[6]) { memcpy(m, mac, 6); }
static void push(const u8 *f, unsigned n) { memcpy(q[qin % 8], f, n); qlen[qin++ % 8] = n; }
unsigned nic_recv(void *buf, unsigned max) {
    if (qin == qout) return 0;
    unsigned n = qlen[qout % 8];
    if (n > max) n = max;
    memcpy(buf, q[qout++ % 8], n);
    return n;
}
/* an ICMP error from 10.0.0.last about the echo f; quote is how much of it is quoted, wrong spoils the quoted number */
static void error(const u8 *f, int type, int last, unsigned quote, int wrong) {
    u8 r[128] = {0}, from[4] = {10, 0, 0, (u8)last};
    memcpy(r, mac, 6); memcpy(r + 6, gw, 6); r[12] = 8;
    r[14] = 0x45; r[17] = (u8)(28 + quote); r[22] = 64; r[23] = 1;
    memcpy(r + 26, from, 4); memcpy(r + 30, f + 26, 4);
    r[34] = (u8)type;
    memcpy(r + 42, f + 14, quote);
    if (wrong) r[42 + 27] ^= 1;
    push(r, 42 + quote);
}
int nic_send(const void *frame, unsigned len) {
    const u8 *f = frame; u8 r[128] = {0};
    if (len > sizeof r) return 0;
    if (f[12] == 8 && f[13] == 6 && f[21] == 1) {   /* who has: the gateway does */
        memcpy(r, f + 6, 6); memcpy(r + 6, gw, 6); memcpy(r + 12, f + 12, 8);
        r[21] = 2; memcpy(r + 22, gw, 6); memcpy(r + 28, f + 38, 4); memcpy(r + 32, f + 22, 10);
        push(r, 60);
    } else if (f[12] == 8 && f[13] == 0 && f[23] == 1 && f[34] == 8) {
        int ttl = f[22], to = f[33];
        if (to == 7) return 1;                                    /* nobody ever answers */
        if (ttl == 1) { error(f, 11, 66, 28, 1); error(f, 11, 67, 20, 0); error(f, 11, 1, 28, 0); }
        else if (to == 8) error(f, 3, 2, 28, 0);                  /* the second router has no way on */
        else if (ttl >= 3) {                                      /* past the silent second router: the host */
            memcpy(r, f, len); memcpy(r, mac, 6); memcpy(r + 6, gw, 6);
            memcpy(r + 26, f + 30, 4); memcpy(r + 30, f + 26, 4); r[34] = 0;
            push(r, len);
        }
    }
    return 1;
}
static void out(const char *s) { fputs(s, stdout); }
int main(void) {
    unsigned rtt;
    net_nodhcp = 1;
    if (!net_init(0x0A00020F)) return 1;
    for (int to = 9; to >= 7; to--) { net_traceroute(0x01010100u + (unsigned)to, out); out("=\n"); }
    printf("%d %d\n", net_ping(0x01010109u, 1, 100, &rtt), net_ping(0x01010108u, 2, 100, &rtt));
    return 0;
}
"""
open(os.path.join(tmp, "trace.c"), "w").write(HOST)
exe = os.path.join(tmp, "trace")
r = subprocess.run(["cc", "-w", "-DNET_NIC", "-Idrivers", "-o", exe, os.path.join(tmp, "trace.c"), "drivers/net.c"], capture_output=True, text=True)
check("traceroute: drivers/net.c builds on this machine", r.returncode == 0, r.stderr)
if r.returncode == 0:
    got = re.sub(r"  (under 10|\d+) ms\n", "\n", subprocess.run([exe], capture_output=True, text=True, timeout=60).stdout).split("=\n")
    got += [""] * (4 - len(got))
    check("traceroute: a router, a silent one, then the host; other people's errors ignored",
          got[0] == "1  10.0.0.1\n2  no reply\n3  1.1.1.9\ntraceroute: reached in 3 hops\n", got[0])
    check("traceroute: unreachable ends it", got[1] == "1  10.0.0.1\n2  10.0.0.2\ntraceroute: that machine says the address cannot be reached\n", got[1])
    check("traceroute: five silent hops end it", got[2] == "".join(f"{i}  no reply\n" for i in range(1, 6)) + "traceroute: stopped, five hops in a row did not answer\n", got[2])
    check("ping: a reply counts, a router's error does not", got[3] == "1 0\n", got[3])

if not shutil.which("qemu-system-aarch64"):
    shutil.rmtree(tmp, ignore_errors=True)
    if fails: print("FAIL:", len(fails), "failed"); sys.exit(1)
    print("SKIP: qemu-system-aarch64 is missing"); sys.exit(0)
subprocess.run(["make", "-s", "-C", "arch/arm64", "kernel8.elf"], check=True, capture_output=True)
KEY = {" ": "spc", ".": "dot"}

def run(tag, argv, ready, open_keys, line_wait):
    log, port = os.path.join(tmp, tag), free_port()
    q = subprocess.Popen(argv + ["-display", "none", "-serial", f"file:{log}", "-qmp", f"tcp:127.0.0.1:{port},server,nowait"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
    def wait_for(t, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if t in uart()[after:]: return True
            time.sleep(0.1)
        return False
    try:
        if not wait_for(ready, 90): check(f"{tag}: comes up", False, uart()[-300:]); return
        s = None
        for _ in range(50):
            try: s = socket.create_connection(("127.0.0.1", port)); break
            except OSError: time.sleep(0.2)
        f = s.makefile("rw"); f.readline()
        def cmd(c, **a):
            f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
            while True:
                r = json.loads(f.readline())
                if "return" in r or "error" in r: return r
        cmd("qmp_capabilities")
        def keys(*k): cmd("human-monitor-command", **{"command-line": "sendkey " + "-".join(k)}); time.sleep(0.2)   # the text shell misses QMP's send-key
        def line(t):
            n = len(uart())
            for c in t: keys(KEY.get(c, c))
            keys("ret")
            return n
        time.sleep(6)
        for k in open_keys: keys(*k)
        time.sleep(2)
        line_wait(line, wait_for, uart)
    finally:
        q.kill(); q.wait()

def pi(line, wait_for, uart):
    n = line("ping 10.0.2.2")
    check("Pi: the gateway answers three times", wait_for("ping: 3 sent, 3 received", 30, n), uart()[-400:])
    n = line("ping 10.0.2.77")
    check("Pi: an address nobody holds gets no reply", wait_for("received", 40, n) and "0 received" in uart()[n:], uart()[n:][-300:])
    n = line("traceroute 10.0.2.2")
    check("Pi: traceroute reaches the gateway in one hop", wait_for("traceroute: reached in 1 hop", 30, n), uart()[n:][-300:])
run("pi", ["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
           "-device", "virtio-keyboard-device", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-kernel", "arch/arm64/kernel8.elf"],
    "M2 input ready", [("f2",)], pi)
shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL:", len(fails), "failed"); sys.exit(1)
print("PASS: ping gets real ICMP replies on the Pi and reports silence as silence, and traceroute names each hop")
