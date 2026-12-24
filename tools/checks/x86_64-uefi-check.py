#!/usr/bin/env python3
"""15.0.0: the x86-64 desktop boots through UEFI firmware (OVMF) in qemu-system-x86_64, on a GOP framebuffer.

`make -C arch/x86_64 efi` builds BOOTX64.EFI (arch/x86_64/efi.c), a PE32+ EFI application that carries kernel64.bin. The
check puts it at EFI/BOOT/BOOTX64.EFI in a directory QEMU serves as a FAT disk (vvfat), boots OVMF headless with no
-kernel (no multiboot at all), and waits for "JT64 desk up". The serial log must show the loader finding GOP at 1024x768
and jumping; the kernel taking the UEFI hand-off (JT64 uefi ok, no multiboot line); the GOP screen (JT64 screen ok
1024x768); a memory map made from UEFI's (150 to 256 MB under -m 256); the APICs quieted and the 8259 timer at 100 Hz;
the ring 3 programs; all four cores of -smp 4 up, found through the RSDP efi.c hands over (15.12.1); and the desktop's own reading of its screen (fb ok, fonts, 12 of 12 icons). The QMP screendump must
pass every desktop assert x86_64-desk-check.py makes (x86_64_screen.py: wallpaper, menu bar, dock, Console, the line).

Discriminating: a copy of the kernel whose kmain ignores the framebuffer efi.c hands over is booted the same way. It
says JT64 screen none, never paints, and the same screen asserts fail in the menu bar, the dock and the Console.
30.32.0, padded rows: many PCs' firmware leaves unseen pixels at the end of each row, and OVMF never does. A copy of efi.c
sets the Bochs display's virtual width to 1088 and says so in GOP's PixelsPerScanLine; the same screen asserts must pass.
30.35.0, a screen above 4 GiB: many PCs put it there, and QEMU's display never is. A copy of efi.c names RAM above 4 GiB
(-m 5120) as the framebuffer; QMP saves that physical memory, and the same screen asserts must pass on it.
30.38.0, red and blue the other way round: some PCs' screens keep red in the low byte, and QEMU's never does. A copy of
efi.c says GOP's format is that one; the screendump, its red and blue exchanged, must pass the same screen asserts.
Skips (exit 0) without clang, ld.lld, an lld-link, qemu-system-x86_64 or OVMF, except on CI (GITHUB_ACTIONS), where a
missing tool is a failure: check.yml installs lld and ovmf, so a skip there would only hide the check.
"""
import json, os, re, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from x86_64_screen import W, H, desktop_faults
root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/x86_64")

def lld_link():   # Debian's lld ships lld-link; a versioned name or `lld -flavor link` does the same job
    for n in ["lld-link"] + ["lld-link-%d" % v for v in range(22, 13, -1)]:
        if shutil.which(n): return n
    return "lld -flavor link" if shutil.which("lld") else None
def ovmf():       # (code, vars) for two pflash drives, or (image, None) for -bios
    for code, var in (("/usr/share/OVMF/OVMF_CODE_4M.fd", "/usr/share/OVMF/OVMF_VARS_4M.fd"), ("/usr/share/OVMF/OVMF_CODE.fd", "/usr/share/OVMF/OVMF_VARS.fd"),
                      ("/usr/share/edk2/ovmf/OVMF_CODE.fd", "/usr/share/edk2/ovmf/OVMF_VARS.fd"), ("/usr/share/edk2/x64/OVMF_CODE.4m.fd", "/usr/share/edk2/x64/OVMF_VARS.4m.fd")):
        if os.path.exists(code) and os.path.exists(var): return code, var
    for b in ("/usr/share/ovmf/OVMF.fd", "/usr/share/qemu/OVMF.fd"):
        if os.path.exists(b): return b, None
    return None
LINK, FW = lld_link(), ovmf()
missing = [t for t in ("clang", "ld.lld", "qemu-system-x86_64") if not shutil.which(t)] + ([] if LINK else ["lld-link"]) + ([] if FW else ["OVMF"])
if missing:
    if os.environ.get("GITHUB_ACTIONS"): print("FAIL: missing on CI: %s (check.yml installs lld and ovmf)" % ", ".join(missing)); sys.exit(1)
    print("SKIP: %s not installed" % ", ".join(missing)); sys.exit(0)
tmp = scratch_dir("x86_64-uefi")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

def build(src_dir, tag, text=None, name="main.c"):   # BOOTX64.EFI from src_dir, or from a copy with one file replaced
    d = src_dir
    if text is not None:
        d = os.path.join(tmp, tag)
        shutil.copytree(src_dir, d, ignore=shutil.ignore_patterns("*.o", "*.bin", "*.obj", "*.EFI"))
        open(os.path.join(d, name), "w").write(text)
    r = subprocess.run(["make", "-C", d, "-B", "efi", "ROOT=" + root, "LLD_LINK=" + LINK], capture_output=True, text=True, timeout=300)
    if r.returncode: print(r.stdout[-1500:], r.stderr[-1500:]); print("FAIL: %s: BOOTX64.EFI does not build" % tag); sys.exit(1)
    return os.path.join(d, "BOOTX64.EFI")

ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
class Guest:
    def __init__(self, efi, tag, cpus=1, mem=256):
        esp = os.path.join(tmp, tag + "-esp", "EFI", "BOOT")
        os.makedirs(esp)
        shutil.copy(efi, os.path.join(esp, "BOOTX64.EFI"))
        if FW[1]:
            var = os.path.join(tmp, tag + "-vars.fd"); shutil.copy(FW[1], var)
            fw = ["-drive", "if=pflash,format=raw,unit=0,readonly=on,file=" + FW[0], "-drive", "if=pflash,format=raw,unit=1,file=" + var]
        else:
            fw = ["-bios", FW[0]]
        self.log, sock = os.path.join(tmp, tag + ".serial"), os.path.join(tmp, tag + ".qmp")
        self.tag, self.n = tag, 0
        self.q = subprocess.Popen(["qemu-system-x86_64", "-machine", "pc", "-smp", str(cpus), "-m", str(mem), "-vga", "std", "-display", "none", "-no-reboot", "-nic", "none",
                                   *fw, "-drive", "format=raw,file=fat:rw:" + os.path.join(tmp, tag + "-esp"),
                                   "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        end = time.time() + 20
        while not os.path.exists(sock) and time.time() < end: time.sleep(0.05)
        s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(sock); self.f = s.makefile("rw"); self.f.readline()
        self.cmd("qmp_capabilities")
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, **({"arguments": a} if a else {})}) + "\n"); self.f.flush()
        while True:
            rr = json.loads(self.f.readline())
            if "return" in rr or "error" in rr: return rr
    def serial(self):   # the firmware's console writes escape sequences and CR LF; the kernel's lines are plain
        raw = open(self.log, "rb").read().decode("latin-1") if os.path.exists(self.log) else ""
        return ANSI.sub("", raw).replace("\r", "\n")
    def wait(self, pred, secs):
        end = time.time() + secs
        while time.time() < end:
            out = self.serial()
            if pred(out) or self.q.poll() is not None: return out
            time.sleep(0.2)
        return self.serial()
    def shot(self):
        self.n += 1
        ppm = os.path.join(tmp, "%s-%d.ppm" % (self.tag, self.n))
        self.cmd("screendump", filename=ppm)
        for _ in range(50):
            if os.path.exists(ppm) and os.path.getsize(ppm) >= W * H * 3: break
            time.sleep(0.1)
        parts = open(ppm, "rb").read().split(b"\n", 3)
        w, h = (int(x) for x in parts[1].split())
        return (w, h), parts[3]
    def kill(self):
        self.q.kill(); self.q.wait()

def jt(out): return [l.strip() for l in out.split("\n") if l.strip().startswith(("JT64", "fonts"))]
stop = lambda o: any(k in o for k in ("JT64 desk up", "JT64 efi FAIL", "JT64 exception", "halted"))

g = Guest(build(arch, "uefi"), "uefi", 4)
try:
    out = g.wait(stop, 240)
    lines = jt(out)
    gop = re.search(r"JT64 efi: GOP (\d+)x(\d+) at (0x[0-9a-f]+)", out)
    check("OVMF runs BOOTX64.EFI and the loader finds GOP at 1024x768", gop is not None and gop.group(1, 2) == ("1024", "768"), out[-600:])
    check("the loader exits boot services and jumps to the kernel", "JT64 efi: kernel at 0x100000, jumping" in out and "JT64 efi FAIL" not in out, out[-400:])
    check("the kernel takes the UEFI hand-off: JT64 uefi ok, and no multiboot line", "JT64 uefi ok" in lines and not any("multiboot" in l for l in lines), lines[:8])
    scr = [l for l in lines if l.startswith("JT64 screen")]
    check("it draws on GOP's framebuffer: JT64 screen ok 1024x768 at the loader's address",
          len(scr) == 1 and gop is not None and scr[0] == "JT64 screen ok 1024x768 at %s" % gop.group(3), (scr, gop and gop.group(3)))
    mem = [int(m.group(1)) for m in (re.fullmatch(r"JT64 memory (\d+) MB", l) for l in lines) if m]
    check("the memory map comes from UEFI's: 150 to 256 MB usable under -m 256", len(mem) == 1 and 150 <= mem[0] <= 256, mem)
    for want in ("JT64 heap ok", "JT64 apic quiet", "JT64 timer 100 Hz, 20 ticks", "JT64 user exit 42", "JT64 timer still ticking",
                 "fonts 3 of 3 ok", "JT64 desk fb ok", "JT64 desk up"):
        check("the log says %s" % want, want in lines, lines[-10:])
    check("all 12 dock icons draw", any(l.startswith("JT64 desk dock 12 of 12 icons") for l in lines), [l for l in lines if "desk dock" in l])
    check("-smp 4: the RSDP efi.c hands over names every core, and cores 1 to 3 each say up once (15.12.1)",
          all(lines.count("JT64 smp: core %d, apic %d up" % (c, c)) == 1 for c in (1, 2, 3)) and "JT64 smp: 4 cores" in lines, [l for l in lines if "smp" in l])
    fr = [l for l in lines if l.startswith("JT64 frames free")]
    check("every ring 3 address space's frames come back", len(fr) == 1 and re.fullmatch(r"JT64 frames free (\d+) of \1 after five address spaces", fr[0]) is not None, fr)
    check("no exception and no FAIL", "JT64 exception" not in out and not any("FAIL" in l for l in lines), lines[-6:])
    size, px = g.shot()
    faults = desktop_faults(size, px)
    check("the screen is the desktop: wallpaper, menu bar, dock and Console, no tribute line", not faults, faults)
finally:
    g.kill()

src = open(os.path.join(arch, "main.c")).read()
anchor = "    int screen = efi ? gop_screen(info) : screen_init();\n"
check("the mutation anchor is in main.c", src.count(anchor) == 1)
if src.count(anchor) == 1:
    m = Guest(build(arch, "nogop", src.replace(anchor, "    int screen = efi ? ((void)gop_screen, 0) : screen_init();   /* the mutation: GOP ignored */\n")), "nogop")
    try:
        out = m.wait(lambda o: "JT64 timer still ticking" in o or stop(o), 240)
        time.sleep(2)
        lines = jt(m.serial())
        size, pxm = m.shot()
        mf = desktop_faults(size, pxm)
        hit = lambda word: any(f.startswith(word) for f in mf)
        check("ignoring GOP's framebuffer: JT64 screen none, no desktop, and the same screen asserts fail in the menu bar, the dock and the Console",
              "JT64 uefi ok" in lines and "JT64 screen none" in lines and "JT64 desk up" not in lines and hit("menu bar") and hit("dock") and hit("Console"),
              (lines[-6:], mf[:4]))
        check("one CPU through UEFI says JT64 smp: 1 core", "JT64 smp: 1 core" in lines and not any(l.startswith("JT64 smp: core") for l in lines), [l for l in lines if "smp" in l])
    finally:
        m.kill()

src = open(os.path.join(arch, "efi.c")).read()
anchor = "    gop_info *gi = gop->mode->info;\n"
check("the padding anchor is in efi.c", src.count(anchor) == 1)
if src.count(anchor) == 1:
    pad = ('    __asm__ volatile ("outw %0,%1" :: "a"((u16)6), "Nd"((u16)0x1CE));      /* the Bochs display\'s virtual width */\n'
           '    __asm__ volatile ("outw %0,%1" :: "a"((u16)1088), "Nd"((u16)0x1CF));\n'
           '    gi->pixels_per_line = 1088;\n')
    p = Guest(build(arch, "padded", src.replace(anchor, anchor + pad), "efi.c"), "padded")
    try:
        out = p.wait(stop, 240)
        lines = jt(out)
        check("rows padded to 1088 pixels: the loader takes the screen and the desktop comes up",
              "JT64 efi FAIL" not in out and "JT64 desk fb ok" in lines and "JT64 desk up" in lines, lines[-6:])
        faults = desktop_faults(*p.shot())
        check("rows padded to 1088 pixels: the screen is the same desktop, not a slanted one", not faults, faults)
    finally:
        p.kill()

anchor = "    gop_info *gi = gop->mode->info;\n"
if src.count(anchor) == 1:   # checked above, for the padded rows
    p = Guest(build(arch, "rgb", src.replace(anchor, anchor + "    gi->format = 0;   /* the mutation: red in the low byte */\n"), "efi.c"), "rgb")
    try:
        out = p.wait(stop, 240)
        lines = jt(out)
        check("red in the low byte: the loader takes the screen and the desktop comes up",
              "JT64 efi FAIL" not in out and "JT64 desk fb ok" in lines and "JT64 desk up" in lines, lines[-6:])
        size, raw = p.shot()
        px = bytearray(raw)
        px[0::3], px[2::3] = raw[2::3], raw[0::3]   # QEMU still shows blue first, so its picture has the two exchanged
        faults = desktop_faults(size, bytes(px))
        check("red in the low byte: every colour is written the other way round, and the desktop is the same", not faults, faults)
    finally:
        p.kill()

anchor = "    u64 fbase = gop->mode->fb_base;\n"
check("the framebuffer anchor is in efi.c", src.count(anchor) == 1)
if src.count(anchor) == 1:
    HIGH = 0x120123000   # RAM above 4 GiB under -m 5120, and not on a 2 MiB boundary
    p = Guest(build(arch, "high", src.replace(anchor, "    u64 fbase = 0x%xull;   /* the mutation: a screen above 4 GiB */\n" % HIGH), "efi.c"), "high", mem=5120)
    try:
        out = p.wait(stop, 240)
        lines = jt(out)
        check("a screen above 4 GiB: the loader takes it, the kernel maps it and the desktop comes up",
              "JT64 efi: GOP 1024x768 at 0x%x" % HIGH in out and "JT64 efi FAIL" not in out and "JT64 screen ok 1024x768 at 0x100123000" in lines
              and "JT64 desk fb ok" in lines and "JT64 desk up" in lines, lines[-6:])
        raw = os.path.join(tmp, "high.raw")
        said = p.cmd("pmemsave", val=HIGH, size=W * H * 4, filename=raw)
        b = open(raw, "rb").read() if os.path.exists(raw) else b""
        check("a screen above 4 GiB: QEMU saves its memory", len(b) == W * H * 4, said)
        if len(b) == W * H * 4:
            px = bytearray(W * H * 3)
            px[0::3], px[1::3], px[2::3] = b[2::4], b[1::4], b[0::4]   # 0x00RRGGBB, low byte first
            faults = desktop_faults((W, H), bytes(px))
            check("a screen above 4 GiB: its own memory holds the same desktop", not faults, faults)
    finally:
        p.kill()
subprocess.run(["make", "-s", "-C", arch, "clean"], capture_output=True)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: x86-64 through UEFI: OVMF runs BOOTX64.EFI, which hands the kernel GOP's 1024x768 framebuffer, UEFI's memory map and the ACPI tables that wake all four cores; the "
      "kernel boots to the desktop with the same pixels as the multiboot path, also when its rows are padded, its red and blue are exchanged or the screen sits above 4 GiB, and a kernel that ignores GOP fails the same screen asserts")
