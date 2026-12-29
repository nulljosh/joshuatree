#!/usr/bin/env python3
"""ARM64 Launchpad (40.5.0): the dock's Apps tile opens the Applications panel, a card about a third of the screen that scrolls.

QEMU's virt machine with ramfb and a USB keyboard and mouse behind a hub (the focus check's setup). Through QMP it:
  - clicks the Apps tile: "launchpad open 62", a centred cream card (408x360 on this 800x600 screen, under 40% of it), the apps used last
    in its first row (the dock's, to begin with), every app after them in order of its name, the Trash and a second Finder not among them;
  - the arrows walk the selection over all of it, the list scrolling after it; every name is one Spotlight finds; "apps" finds nothing;
  - a wheel notch scrolls half a row, the title and chips stay as they were and nothing is drawn outside the card;
  - each chip lists its own apps, the seven together every app once; Tab goes round them and a click turns one on and off;
  - Enter opens an app and it leads the row next time; a click opens one, at the end of the scrolled list too; Esc and a click outside
    close the card and the desktop is back pixel for pixel; Spotlight still opens the Calculator.
Skips (exit 0) when clang's aarch64 target, ld.lld or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-launchpad-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
if subprocess.run(["make", "-C", arch], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make` does not build"); sys.exit(1)
fails = []

W, H = 800, 600                                            # scale 1, the same dock math as the focus check
icon = max(16, min(H * 7 // 100, (min(740, W - 40) - 2 * 10 - 15 * 6) // 16))
dock_x0, dock_y0 = (W - (16 * icon + 15 * 6 + 2 * 10)) // 2, H - icon - 2 * 10 - 24
def slot_centre(slot): return dock_x0 + 10 + slot * (icon + 6) + icon // 2, dock_y0 + 10 + icon // 2
CREAM, RED = (0xfa, 0xf8, 0xf4), (0xff, 0x5f, 0x57)
CARD_W, CARD_H, PAD, HEAD, CW, CH, COLS = 408, 360, 14, 80, 76, 78, 5   # keys.c: 7/12 of the width, 3/5 of the height
LP_SLOTS = [s_ for s_ in range(1, 67) if s_ not in (11, 18)]   # slot 18 is the Finder, which is the Files tile (slot 1); 11 is the Trash, no app
N = len(LP_SLOTS)   # 62
RECENT = ["Files", "Blackcomb", "Mail", "Photos", "Calendar"]   # nothing opened yet: the dock's apps

tmp = scratch_dir("arm64-launchpad")
log, sock = tmp + "/uart", tmp + "/qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none", "-device", "ramfb",
                      "-device", "pcie-root-port,id=rp,chassis=1", "-device", "qemu-xhci,id=x,bus=rp",
                      "-device", "usb-hub,id=h,bus=x.0,port=1",
                      "-device", "usb-kbd,bus=x.0,port=1.1", "-device", "usb-mouse,id=m1,bus=x.0,port=1.2",
                      "-display", "none", "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                      "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
def wait_for(pred, tries=60):
    for _ in range(tries):
        if pred(uart()): return True
        time.sleep(0.1)
    return False
def has(text, after=0): return lambda u: text in u[after:]
try:
    if not wait_for(has("usb ready: 1 kbd, 1 mouse"), 300):
        fails.append(f"the keyboard and mouse behind the hub did not come up, got {uart()[-600:]!r}"); raise SystemExit
    s_ = socket.socket(socket.AF_UNIX); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    cmd("qmp_capabilities")
    time.sleep(0.5)
    def shot():
        path = tmp + "/shot%d.ppm" % time.monotonic_ns()
        cmd("screendump", filename=path)
        for _ in range(30):
            if os.path.exists(path) and os.path.getsize(path) >= W * H * 3: break
            time.sleep(0.1)
        parts = open(path, "rb").read().split(b"\n", 3)
        img = (int(parts[1].split()[0]), parts[3]); os.remove(path); return img
    def px(img, x, y): i = (y * img[0] + x) * 3; return tuple(img[1][i:i + 3])
    def region(img, x, y, w, h): return [px(img, i, j) for j in range(y, y + h) for i in range(x, x + w)]
    def ink(img, box): return sum(1 for c in region(img, *box) if max(c) < 0x80)
    def card_box(img):   # the cream card: the bounding box of cream pixels above the dock
        xs, ys = [], []
        for y in range(26, dock_y0 - 4):
            row = [x for x in range(W) if px(img, x, y) == CREAM]
            if len(row) > 100: xs += [row[0], row[-1]]; ys.append(y)
        if not xs: return None
        h = max(ys) - min(ys) + 1   # the rounded corners trim a row or two off the top and bottom
        return (min(xs), min(ys) - (CARD_H - h) // 2, max(xs) - min(xs) + 1, CARD_H if CARD_H - 4 <= h <= CARD_H else h)
    base = shot()
    pos = [W // 2, H // 2]
    def move_to(x, y):
        while (pos[0], pos[1]) != (x, y):
            dx = max(-100, min(100, x - pos[0])); dy = max(-100, min(100, y - pos[1]))
            cmd("input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": dx}}, {"type": "rel", "data": {"axis": "y", "value": dy}}])
            pos[0] += dx; pos[1] += dy
            if not wait_for(has(f"mouse {pos[0]},{pos[1]}\n"), 40): return False
        return True
    def press(button):
        cmd("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": button}}])
        cmd("input-send-event", events=[{"type": "btn", "data": {"down": False, "button": button}}])
    def click(x, y, want):
        n = len(uart())
        if not move_to(x, y): fails.append(f"could not move the pointer to {x},{y}"); return False
        press("left")
        if not wait_for(has(want, n), 80): fails.append(f"a click at {x},{y} printed no {want!r}, got {uart()[n:][-300:]!r}"); return False
        time.sleep(0.3); return True
    def key(*qcodes):
        cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(0.25)
    def chosen(after=0): return re.findall(r"launchpad: (\d+) ([\w ]+)\n", uart()[after:])
    def step(k, moves=True):   # one key, then the selection line it prints
        n = len(uart()); key(k)
        if moves: wait_for(lambda u: "launchpad: " in u[n:], 80)
        return chosen(n)[-1:]
    def want(k, name, label):
        got = step(k)
        if not got or got[0][1] != name: fails.append(f"{label}: expected {name}, got {got}"); return False
        return True
    def open_card():
        n = len(uart())
        if not click(*slot_centre(1), "launchpad open %d" % N): return None
        if not wait_for(lambda u: chosen(n), 80): fails.append("the Launchpad chose nothing"); return None
        time.sleep(0.5); return chosen(n)[-1]
    def closed(label):
        if region(base, *around) != region(shot(), *around): fails.append(f"{label} did not put the desktop back pixel for pixel"); return False
        return True

    ok = open_card() is not None
    if ok:
        a = shot(); box = card_box(a)
        if not box or (box[2], box[3]) != (CARD_W, CARD_H): fails.append(f"the Launchpad card is not {CARD_W}x{CARD_H} cream, got {box}")
        elif abs((box[0] + box[2] // 2) - W // 2) > 2: fails.append(f"the card is not centred: x {box[0]}, width {box[2]}")
        elif box[2] * box[3] > W * H * 2 // 5: fails.append(f"the card is more than 40% of the screen: {box}")
        else:
            print(f"  ok: the Apps tile opens a centred cream card, {box[2]}x{box[3]} at {box[0]},{box[1]}")
            x0, y0 = box[0], box[1]
            around = (x0, y0, CARD_W, min(CARD_H + CH, dock_y0 - 4 - y0))   # the card and the strip under it, where a cut row is drawn first
            def cell(row, col, scroll=0):   # row 0 is the apps used last; the grid starts at row 1
                return x0 + PAD + col * CW, y0 + HEAD + (4 if row == 0 else 4 + CH + 8 + (row - 1) * CH) - scroll
            bare = [(r, c) for r in range(3) for c in range(COLS) if sum(1 for p in region(a, cell(r, c)[0] + 14, cell(r, c)[1] + 6, 48, 48) if p != CREAM) < 300]
            if bare: fails.append(f"cells with no icon art: {bare}")
            else: print("  ok: the first three rows carry icon art")
            dim = [(r, c) for r in range(2) for c in range(COLS) if (r, c) != (0, 0) and not ink(a, (cell(r, c)[0] + 4, cell(r, c)[1] + 58, CW - 8, 16))]
            if dim: fails.append(f"cells with no name in dark ink: {dim}")
            total = len(RECENT) + N
            names = [chosen()[-1]]
            for _ in range(total - 1): names += step("right") or [("0", "?")]
            nm = [g[1] for g in names]
            grid = names[len(RECENT):]
            if nm[:len(RECENT)] != RECENT: fails.append(f"the first row is not the dock's apps: {nm[:len(RECENT)]}")
            else: print("  ok: the first row is " + ", ".join(RECENT))
            if sorted(int(g[0]) for g in grid) != LP_SLOTS: fails.append(f"the grid does not list every app once: {nm}")
            elif nm[len(RECENT):] != sorted(nm[len(RECENT):], key=str.lower): fails.append(f"the grid is not in order of name: {nm[len(RECENT):]}")
            else: print("  ok: then all " + str(N) + " by name: " + ", ".join(nm[len(RECENT):]))
            if "Trash" in nm: fails.append(f"the Trash is in the grid, and it is no app: {nm}")
            if "Finder" in nm: fails.append(f"Finder is listed beside Files: {nm}")
            if step("right", moves=False): fails.append("the selection went past the last app")
            if "launchpad scroll" in uart() or region(shot(), x0 + PAD, y0 + HEAD, CARD_W - 2 * PAD - 8, 200) == region(a, x0 + PAD, y0 + HEAD, CARD_W - 2 * PAD - 8, 200):
                fails.append("the list did not scroll after the selection")
            else: print("  ok: the list scrolls after the selection")
            # every name the panel shows is one Spotlight finds
            n0 = len(uart()); key("esc"); wait_for(has("launchpad close", n0), 80)
            if closed("Esc"): print("  ok: Esc closes the card, desktop back pixel for pixel")
            missing = []
            for name in nm[len(RECENT):]:
                n = len(uart()); key("f1"); wait_for(has("spotlight open", n), 30)
                word = name.lower().split()[0]   # 19.13.0: the first word (Vancouver Vice): QMP types no space
                for ch in word: key(ch)
                time.sleep(0.2)
                hit = re.findall(r"spotlight: (\w+) (\d+)\n", uart()[n:])[-1:]
                if not hit or hit[0][0] != word or int(hit[0][1]) < 1: missing.append(name)
                key("esc"); wait_for(has("spotlight close", n), 30)
            if missing: fails.append(f"names the Launchpad shows that Spotlight does not find: {missing}")
            else: print("  ok: all " + str(N) + " names are found by Spotlight: one list drives both")
            n = len(uart()); key("f1"); wait_for(has("spotlight open", n), 30)
            for ch in "apps": key(ch)
            time.sleep(0.2)
            if re.findall(r"spotlight: apps (\d+)\n", uart()[n:])[-1:] != ["0"]: fails.append("Spotlight lists Apps, which is the Launchpad itself")
            key("esc"); wait_for(has("spotlight close", n), 30)
            # the wheel, the chips and the arrows up and down
            if open_card():
                move_to(30, 300); time.sleep(0.3)
                top = shot(); n = len(uart()); press("wheel-down")
                got = wait_for(lambda u: re.findall(r"launchpad scroll 39 of (\d+)\n", u[n:]), 80); time.sleep(0.3)
                if not got: fails.append(f"a wheel notch did not scroll half a row: {uart()[n:][-300:]!r}")
                else:
                    m = shot()
                    head, under = (x0 + PAD, y0 + 3, CARD_W - 2 * PAD - 8, HEAD - 6), (x0, y0 + CARD_H, CARD_W, around[3] - CARD_H)
                    if region(m, *head) != region(top, *head): fails.append("a row scrolled up ran over the title or the chips")
                    elif region(m, *under) != region(base, *under): fails.append("a row the card cuts was left on the desktop under it")
                    else: print("  ok: a wheel notch scrolls the list; the title stays and nothing leaves the card")
                    n = len(uart()); press("wheel-up")
                    if not wait_for(lambda u: "launchpad scroll 0 of" in u[n:], 80): fails.append("the wheel did not scroll back")
                want("down", nm[len(RECENT)], "Down from the first row"); want("down", nm[len(RECENT) + COLS], "Down in the grid")
                want("up", nm[len(RECENT)], "Up in the grid"); want("up", RECENT[0], "Up to the first row")
                if step("left", moves=False): fails.append("Left moved past the first app")
                counts = []
                for _ in range(8):
                    n = len(uart()); key("tab"); wait_for(lambda u: "launchpad chip " in u[n:], 80)
                    counts += re.findall(r"launchpad chip (\w+) (\d+)\n", uart()[n:])[-1:]
                if len(counts) != 8 or sum(int(c) for _, c in counts[:7]) != N or any(c == "0" for _, c in counts) or counts[7] != ("All", str(N)):
                    fails.append(f"Tab did not go round seven chips that share out {N} apps: {counts}")
                else: print("  ok: Tab goes round the chips: " + ", ".join(f"{a_} {b_}" for a_, b_ in counts[:7]))
                if click(x0 + PAD + 10, y0 + 58, "launchpad chip Utilities") and click(x0 + PAD + 10, y0 + 58, "launchpad chip All"):
                    print("  ok: a click turns a chip on, and off again")
                n = len(uart()); key("esc"); wait_for(has("launchpad close", n), 80)
            # Enter opens, and what was opened leads the row
            if open_card():
                for _ in range(3): step("right")
                want("right", "Calendar", "Right to Calendar")
                nn = len(uart()); key("ret")
                if not wait_for(has("M3c window calendar first frame", nn), 100): fails.append(f"Enter on Calendar did not start it, got {uart()[nn:][-300:]!r}")
                else:
                    print("  ok: Enter on Calendar closes the card and starts it at EL0")
                    key("esc"); wait_for(has("M3c app calendar exit 0", nn), 100)
                    time.sleep(0.5); base = shot()
                    first = open_card()
                    if not first or first[1] != "Calendar": fails.append(f"Calendar, opened last, does not lead the row: {first}")
                    else: print("  ok: the app opened last leads the row")
                    # the end of the list, by the wheel, and a click there
                    move_to(30, 300)
                    for _ in range(40):
                        n = len(uart()); press("wheel-down")
                        if not wait_for(lambda u: "launchpad scroll " in u[n:], 15): break
                    end = re.findall(r"launchpad scroll (\d+) of (\d+)\n", uart())[-1:]
                    if not end or end[0][0] != end[0][1]: fails.append(f"the wheel did not reach the end of the list: {end}")
                    else:
                        time.sleep(0.3)
                        cx, cy = cell(1 + (N - 1) // COLS, (N - 1) % COLS, int(end[0][0]))
                        if click(cx + CW // 2, cy + 30, "launchpad close"):
                            time.sleep(3); key("esc"); move_to(30, 300); time.sleep(1); base = shot()   # the arrow off the card first
                            first = open_card()
                            if not first or first[1] != nm[-1]: fails.append(f"a click on the last app at the end of the list opened {first}, not {nm[-1]}")
                            else: print("  ok: a click at the end of the scrolled list opens " + nm[-1])
                    if not click(30, 300, "launchpad close"): pass
                    elif closed("a click outside the card"): print("  ok: a click outside the card closes it")
            # a click on the Calculator, under its chip
            if open_card() and click(x0 + PAD + 10, y0 + 58, "launchpad chip Utilities"):
                at = 0
                got = chosen()[-1:]
                while got and got[0][1] != "Calculator" and at < 30: got = step("right"); at += 1
                nn = len(uart())
                if not got or got[0][1] != "Calculator": fails.append(f"no Calculator among the Utilities: {got}")
                elif at >= COLS * 3: fails.append(f"the Calculator is out of the first view: {at}")
                elif click(x0 + PAD + at % COLS * CW + CW // 2, y0 + HEAD + 4 + at // COLS * CH + 30, "calc open"):
                    c = shot()
                    reds = [(x, y) for y in range(26, dock_y0) for x in range(W // 2, W) if px(c, x, y) == RED]   # the Console's dot is on the left
                    if "launchpad close" not in uart()[nn:] or not reds: fails.append("the Calculator cell did not close the card and open the Calculator")
                    else:
                        print("  ok: a click on the Calculator closes the card and opens it")
                        click(reds[0][0], reds[0][1], "calc closed")
            # Spotlight still reaches the Calculator
            nn = len(uart()); key("f1"); wait_for(has("spotlight open", nn), 30)
            for ch in "calc": key(ch)
            key("ret")
            if not wait_for(has("calc open", nn), 30): fails.append("Spotlight no longer opens the Calculator")
            else: print("  ok: Spotlight still opens the Calculator")
    if "KERNEL CRASH" in uart(): fails.append("the kernel crashed")
except SystemExit:
    pass
finally:
    q.kill(); q.wait()
subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
for m in fails: print("FAIL: " + m)
if fails: sys.exit(1)
print("PASS: the Apps tile opens a third-of-the-screen panel of every app, that scrolls, filters and opens them")
