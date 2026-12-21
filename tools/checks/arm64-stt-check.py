#!/usr/bin/env python3
"""Samantha hears on the Pi itself (30): the speech model in arch/arm64/stt.c, read off the card as JT/HEARING.STT, in headless
QEMU with no network card. The heartest kernel has no microphone: a recording on the card (JT/HEARD.PCM) stands in for one.

The model is tiny and random (tools/llm/tiny_stt.py), so the words are nonsense on purpose. What is proved is that the kernel
does the real thing's every sum: tiny_stt.py holds a second implementation, in plain Python and float64, and the words must be
the same. The seed is one where every token wins clearly. The real model hears real recordings in .github/workflows/hearing.yml.

  1. Double-tap and hold Space, release: "you: " and the words, "on this computer", and they reach `sam`.
  2. A changed byte and a file cut short: a plain line, and no words. With no file nothing on this computer is tried.
  3. The STT_BREAK build (no rotary positions) must NOT match: the check can tell.
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools is missing.
--real HEARING.STT SOUND.wav=WORDS is 30's gate instead: the real model, a recorded sentence, no network, the right words.
Usage: tools/checks/arm64-stt-check.py [--real HEARING.STT SOUND.wav=WORDS]   (from anywhere)
"""
import json, os, re, shutil, socket, struct, subprocess, sys, tempfile, threading, time
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.abspath(os.path.join(here, "..", "..")); arch = os.path.join(root, "arch/arm64")
sys.path[:0] = [here, os.path.join(root, "tools/llm")]
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
import tiny_stt
from sdcard import PART, build_card
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  (%s)" % (detail,)), flush=True)
    if not ok: fails.append(name)
tmp = tempfile.mkdtemp(prefix="jt-arm-stt-"); env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def build(extra=""):
    r = subprocess.run(["make", "-C", arch, "hear-kernel8.elf", "LLM_CFLAGS=" + extra], capture_output=True, text=True)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
def card(name, model, pcm, big=False):
    path, blob = os.path.join(tmp, name + ".img"), os.path.join(tmp, "blob")
    if big:   # a FAT32 partition with room, as tools/flash-pi.sh leaves a card
        part, n = 2048, 256 << 11; mbr = bytearray(512); struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\xfe\xff\xff", 0x0C, b"\xfe\xff\xff", part, n); mbr[510:] = b"\x55\xaa"
        with open(path, "wb") as f: f.write(mbr); f.truncate((part + n) * 512)
        subprocess.run(["mkfs.fat", "-F", "32", "-s", "4", "--offset", str(part), path, str(n // 2)], check=True, stdout=subprocess.DEVNULL)
    else: build_card(path, False); part = PART
    def mt(*a): assert subprocess.run([a[0], "-i", "%s@@%d" % (path, part * 512), *a[1:]], capture_output=True, env=env).returncode == 0, a
    mt("mmd", "::JT")
    for data, to in ((model, "::JT/HEARING.STT"), (struct.pack("<%dh" % len(pcm), *pcm), "::JT/HEARD.PCM"), (b"skip the first-boot account setup\n" if big else None, "::NOSETUP.TXT")):
        if data is not None: open(blob, "wb").write(data); mt("mcopy", blob, to)
    return path

class Boot:
    def __init__(self, name, disk, secs=240, mem=2048):
        self.log, sock = os.path.join(tmp, name + ".uart"), os.path.join(tmp, name + ".qmp")
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", str(mem), "-global", "virtio-mmio.force-legacy=false", "-nic", "none",
                                   "-device", "ramfb", "-device", "virtio-keyboard-device", "-drive", "if=none,id=card,file=%s,format=raw" % disk, "-device", "virtio-blk-device,drive=card",
                                   "-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "hear-kernel8.elf")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.dog = threading.Timer(secs, self.q.kill); self.dog.daemon = True; self.dog.start()
        if not self.wait("M2 input ready", 40): raise SystemExit("FAIL: %s did not boot: %r" % (name, self.uart()[-600:]))
        time.sleep(.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities"); self.cmd("send-key", keys=[{"type": "qcode", "data": "f2"}])
        if not self.wait("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal: %r" % self.uart()[-300:])
        time.sleep(.4)
    def __enter__(self): return self
    def __exit__(self, *a): self.dog.cancel(); self.q.kill(); self.q.wait()
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait(self, pattern, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if re.search(pattern, self.uart()[after:]): return True
            time.sleep(.1)
        return False
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def space(self, down): self.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "spc"}}}])
    def speak(self, until, secs=60):   # tap, hold, release: what came out after
        at = len(self.uart()); self.space(True); time.sleep(.05); self.space(False); time.sleep(.1); self.space(True)
        self.wait("voice: listening", 5, at); time.sleep(.6); self.space(False); self.wait(until, secs, at); time.sleep(.6)
        return self.uart()[at:]
squash = lambda s: re.sub(r"\s", "", s)
def words(out): m = re.search(r"on this computer\r?\nyou: (.*?)\r?\n(?:sam|samantha|llm|agent|\S* ?%)", out, re.S); return " ".join(m.group(1).split()) if m else None

try:
    if sys.argv[1:2] == ["--real"]:
        path, want = sys.argv[3].split("=", 1); raw = open(path, "rb").read()[44:]; plain = lambda s: re.sub(r"[^a-z0-9 ]", "", s.lower()).split()
        build()
        with Boot("real", card("real", open(sys.argv[2], "rb").read(), struct.unpack("<%dh" % (len(raw) // 2), raw), True), 1800) as b:
            out = b.speak(r"you: .*\n(.*\n)+", 1500); got = words(out); print("  heard: %r\n  %s" % (got, re.findall(r"hear: \d+ ms.*", out)), flush=True)
            check("no network, and the right words", got and plain(got) == plain(want), out[-500:])
            check("they reach her", "no network" in out or "no service" in out or "sam:" in out, out[-300:])
        if not fails: print("PASS: 30's gate: a recorded sentence comes back as the right words with no network at all")
    else:
        seed = 1
        while True:
            t = tiny_stt.Tiny(seed); pcm = tiny_stt.sound(seed, 16000 * 2); want, made = t.hear(pcm)
            if t.margin > .003 and len(made) > 8 and len(set(want)) > 5: break
            seed += 1
        f = os.path.join(tmp, "m"); size = t.write(f); whole = open(f, "rb").read(); print("arm64 stt: a tiny random model (seed %d, %d bytes) must hear %r" % (seed, size, want), flush=True)
        build()
        with Boot("good", card("good", whole, pcm)) as b:
            out = b.speak("you: "); check("hold Space and talk, with no network: the words, sound for sound", squash(words(out) or "") == squash(want), "%r, not %r: %s" % (words(out), want, out[-400:]))
            check("it ran beside the desktop", "nettask: done" in out, out[-300:])
            check("the words reach her", re.search("samantha: no|sam: ", out), out[-300:])
            b.wait("%", 5); out = b.speak("you: "); check("again, from memory: the same words", squash(words(out) or "") == squash(want), out[-300:])
            at = len(b.uart())   # 30.0.1: the same in her own window, where only what was said shows
            for k in ("s", "a", "m", "ret"): b.cmd("send-key", keys=[{"type": "qcode", "data": k}]); time.sleep(.2)
            check("her chat view opens", b.wait(r"tui\| view", 10, at)); out = b.speak(r"tui\| line you: .*\n(.*\n)*tui\| view"); lines = re.findall(r"tui\| line (.*)", out)
            check("held Space there too: your words are a line of the conversation, the timing is not", any(l.startswith("you: " + want.split()[0]) for l in lines) and not [l for l in lines if l.startswith("hear: ")], lines)
        broken = bytearray(whole); broken[size // 2] ^= 1
        for name, blob in (("a changed byte", bytes(broken)), ("a file cut short", whole[:size - 5000])):
            with Boot(name.replace(" ", ""), card("bad", blob, pcm)) as b: out = b.speak("damaged or unfinished", 20); check(name + ': "damaged or unfinished"', "damaged or unfinished" in out and "you: " not in out, out[-300:])
        with Boot("nofile", card("none", None, pcm)) as b: out = b.speak("hear: no words|no speech service|needs Wi-Fi", 20); check("no file: this computer does not pretend", "on this computer" not in out and "you: " not in out, out[-300:])
        build("-DSTT_BREAK")
        with Boot("broken", card("good", whole, pcm)) as b: out = b.speak("you: "); check("the build with no rotary positions does not match: the check can tell", words(out) is not None and squash(words(out)) != squash(want), out[-300:])
        if not fails: print("PASS: the Pi hears by itself: the model on the card runs exactly, with no network, and a bad card gets a plain line")
finally:
    for f in ("stt.o", "llm.o", "llm.cfg", "hear-kernel8.elf"):   # the next build must not be handed the broken one
        if os.path.exists(os.path.join(arch, f)): os.remove(os.path.join(arch, f))
    shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
