#!/usr/bin/env python3
"""41, first slice: Notes draws Markdown (headings, **bold**, bullets) and the file stays the plain text it was.
A reference note is put on the card, Notes opens it in the preview and the editor, a list line is continued with Enter,
and the card holds the same document with exactly that line more. JT_NOTES_SHOTS=DIR keeps both screens.
Usage: tools/checks/arm64-notes-markdown-check.py   (from the repo root)
"""
import json, os, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mtype", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-notes-md"))
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-600:]))
    if not ok: fails.append(name)

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=600)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)

card = str(tmp / "card.img"); build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *map(str, a[1:])], capture_output=True, env=MT)
mt("mmd", "::JT"); mt("mmd", "::JT/NOTES"); mt("mmd", "::JT/NOTES/NOTES")
DOC = b"Trip to the coast\n## What to pack\n- tent and **two** pegs\n- stove\n\nLeave **before eight** on Friday.\n"
(tmp / "doc").write_bytes(DOC); mt("mcopy", tmp / "doc", "::JT/NOTES/NOTES/N0000001.TXT")
LONG = b"A long note\n" + b"a line of plain words that goes on a while\n" * 80   # 3,452 bytes: 40.2.0 and 40.3.0 faulted at launch on a note past 117
(tmp / "long").write_bytes(LONG); mt("mcopy", tmp / "long", "::JT/NOTES/NOTES/N0000002.TXT")
log, sock, shot = tmp / "uart", tmp / "qmp", tmp / "shot.ppm"
def boot():
    if log.exists(): log.unlink()
    return subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-nic", "none",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
q = boot()
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        if q.poll() is not None: return False
        time.sleep(0.1)
    return False
try:
    if not wait_for("M2 input ready", 60): print("FAIL: did not boot: %r" % uart()[-600:]); sys.exit(1)
    time.sleep(3.0)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    def key(*qcodes, gap=0.3): command("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(gap)
    def screen():
        command("screendump", filename=str(shot)); time.sleep(0.3)
        parts = shot.read_bytes().split(b"\n", 3); sw, _ = map(int, parts[1].split()); d = parts[3]
        return lambda x, y: tuple(d[(y * sw + x) * 3:(y * sw + x) * 3 + 3])
    BOLD, HEADING = (640, 115), (580, 115)
    def keep(name):
        command("screendump", filename=str(shot)); time.sleep(0.3)
        if os.environ.get("JT_NOTES_SHOTS"): shutil.copy(shot, Path(os.environ["JT_NOTES_SHOTS"]) / (name + ".ppm"))
    for _ in range(8): key("right", gap=0.12)
    n = len(uart()); key("ret")
    check("Notes opens with the note listed", wait_for("notes: folders=01 notes=02", 20, n), uart()[n:][-400:])
    time.sleep(1.5); keep("list")
    n = len(uart()); key("ret")
    check("Enter opens it", wait_for("notes: edit=N0000001.TXT", 10, n), uart()[n:][-400:])
    time.sleep(1.0); keep("editor")
    for _ in range(3): key("up", gap=0.15)   # the caret opens at the end
    key("end"); key("ret")
    for ch in "rope": key(ch, gap=0.1)
    time.sleep(0.5); keep("typed")
    def tap(x, y):   # the buttons along the editor's top, on the 800x600 screen
        command("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}}, {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}])
        time.sleep(0.2)
        for down in (True, False):
            command("input-send-event", events=[{"type": "btn", "data": {"button": "left", "down": down}}]); time.sleep(0.25)
    n = len(uart()); tap(*BOLD)
    check("Bold wraps the word at the caret", wait_for("notes: bold", 5, n), uart()[n:][-300:])
    for _ in range(2): key("down", gap=0.15)
    n = len(uart()); tap(*HEADING)
    check("Heading marks the line", wait_for("notes: heading", 5, n), uart()[n:][-300:])
    time.sleep(0.8); keep("buttons")
    n = len(uart()); key("esc")
    check("Esc saves", wait_for("notes: saved=", 10, n), uart()[n:][-400:])
    time.sleep(1.0)
    got = mt("mtype", "::JT/NOTES/NOTES/N0000001.TXT").stdout
    want = DOC.replace(b"- stove\n", b"- stove\n- **rope**\n").replace(b"Leave ", b"# Leave ")
    check("the file is the same plain Markdown, and Enter went on with the list", got == want, got)
    time.sleep(0.8); started = len(uart()); key("down"); n = len(uart()); key("ret")
    check("a long note opens (its buffers fit what an app is given)", wait_for("notes: edit=N0000002.TXT", 10, n), uart()[n:][-400:])
    time.sleep(1.5); key("x"); n = len(uart()); key("esc")
    check("and takes a letter and saves", wait_for("notes: saved=", 10, n) and mt("mtype", "::JT/NOTES/NOTES/N0000002.TXT").stdout == LONG + b"x", uart()[n:][-600:])
    check("no app fault", "EL0 fault" not in uart()[started:] and "stopped working" not in uart(), uart()[started:][-600:])
    check("no kernel crash", "KERNEL CRASH" not in uart() and q.poll() is None, uart()[-400:])
finally:
    q.kill(); q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
if fails: print("FAIL: %d of the notes markdown checks" % len(fails)); sys.exit(1)
print("PASS: Notes draws Markdown and saves it as plain text")
