#!/usr/bin/env python3
"""30.52.0: Doorstock on the Pi (user/doorstock.c): a garage door shop's parts, jobs and today's load, in the phone's own backup file. No network.

First its file and its rules, compiled here and run on their own under ASan and UBSan: PHONE, a backup the phone's Swift wrote, reads in
and goes back out with nothing lost; the same file cut short at every byte is refused and kept as STOCK.OLD; a file with more in it than
fits is never written over; a job takes its parts once and never below nothing. When ../doorstock and swiftc are here the phone's own
code (Models.swift) reads what the Pi wrote, and its two spreadsheets are compared line for line. Then headless QEMU on the build whose
clock stands at the end of March 2026: counting, a job made, scheduled, loaded and completed, a restart, the phone's file, a broken one.
Discriminating: drop `!j->taken` and the parts go twice; skip STOCK.OLD or the lock and a shop's stock is lost. Each fails.
JT_DOORSTOCK_NATIVE=1 runs only the first half, JT_DOORSTOCK_SHOTS=DIR keeps the pictures."""
import json, os, shutil, socket, subprocess, sys, time
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
W, H, SHOTS = 800, 600, os.environ.get("JT_DOORSTOCK_SHOTS")
PHONE = r"""{"parts":[{"quantity":6,"costCents":1299,"category":"Springs","name":"Torsion Spring .225 x 24\"","length":24,"insideDiameter":1.75,"wire":0.225,"wind":"LH","lowStockThreshold":2,"id":"181296D2-B276-4EBC-93B4-CC241695D2A7"},{"quantity":4,"category":"Springs","name":"Torsion Spring .250 x 30\"","lowStockThreshold":2,"id":"20A1771F-1255-4036-8808-D8EEF62CC7AE"},{"quantity":3,"category":"Springs","name":"Extension Spring 120 lb","lowStockThreshold":2,"id":"8371C731-00DC-480D-9BA3-2601D7B34C05"},{"id":"50E7FCD9-360F-4C0E-BD1D-7ABC9A285B51","quantity":10,"lowStockThreshold":2,"name":"Cable 8' Door","category":"Cables"},{"category":"Cables","lowStockThreshold":2,"name":"Cable 7' Door","id":"EFF65115-C000-48DB-B741-B895574CAD4F","quantity":8},{"category":"Rollers","name":"Roller 2\" Nylon","id":"33F13CFE-EDDF-48DD-A04B-189EAEF16E15","quantity":20,"lowStockThreshold":2},{"category":"Rollers","name":"Roller 3\" Steel","lowStockThreshold":2,"quantity":12,"id":"0ADBCE01-BB8A-4D2D-88B1-D9DA4E758DE6"},{"quantity":15,"id":"A07021BD-A6FD-4CE1-B13B-E760BB23AD8D","name":"Hinge #1","category":"Hardware","lowStockThreshold":2},{"quantity":15,"id":"F8A10488-C552-4492-811D-20D67E6B6DD9","category":"Hardware","name":"Hinge #2","lowStockThreshold":2},{"quantity":5,"id":"B31C3CDC-B088-44CF-AF3B-043AEF6C11B4","name":"Bottom Bracket Pair","category":"Hardware","lowStockThreshold":2},{"quantity":2,"id":"B8484D92-F8E6-4C1B-816A-A92303D68906","name":"LiftMaster 87504-267","category":"Openers","lowStockThreshold":2},{"quantity":2,"id":"433AF7F3-0876-4323-ACEF-0DE6AD8D99EE","name":"LiftMaster 84602","category":"Openers","lowStockThreshold":2},{"quantity":8,"category":"Openers","id":"2C76C51D-EDBD-4324-B1C2-7002CCE14E61","name":"LiftMaster Remote 893MAX","lowStockThreshold":2},{"quantity":6,"category":"Seals","id":"8E82DF0F-6B48-46FB-A842-F720C10A00CE","name":"Weather Seal 9'","lowStockThreshold":2},{"quantity":4,"category":"Seals","id":"98DA16F6-6C99-4125-9BB3-7A27D4DDFF90","name":"Weather Seal 16'","lowStockThreshold":2}],"jobs":[{"status":"Scheduled","created":820018098.899384,"stockDeducted":false,"customer":"José \"Joe\" O'Neil \/ Sons","assignee":"m1","detail":"gate code 4411\nsecond line \\ tab\t.","address":"12 Main St, Langley","id":"36C763AF-5429-4DBC-9C78-08E89AE4A6BA","scheduled":796694400.5,"parts":[{"quantity":2,"partID":"181296D2-B276-4EBC-93B4-CC241695D2A7"},{"quantity":1,"partID":"11C8EFD4-D92F-4588-B7DE-A5661E8BCD64","unitCostCents":5}]},{"customer":"Done","status":"Paid","created":820018098.899396,"id":"C3245729-D829-4FAC-BB2F-063DA8B182CB","address":"","stockDeducted":true,"detail":"","parts":[],"completed":795692800}],"history":[{"partName":"Hinge #1","date":820018098.899432,"id":"AB471310-390A-47D2-A6CB-830A0A8C0355","delta":-3,"reason":"Job: José"}]}"""
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)


tmp = scratch_dir("arm64-doorstock")
code = open(os.path.join(root, "user", "doorstock.c")).read(); cut = lambda a, b: code[code.index(a):code.index(b, code.index(a))]
native = """#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define JT_DATA
static int clock_, wfail, glen, wrote, olds; static const char *give; static char kept_[1 << 20], old[1 << 20];
static int jt_time(int z) { (void)z; return clock_; }
static int jt_readfile(const char *n, void *b, unsigned m) { (void)n; if (glen < 0) return glen; int k = glen < (int)m ? glen : (int)m; memcpy(b, give, (size_t)k); return k; }
static int jt_writefile(const char *n, const void *b, unsigned m) { if (wfail) return -5; if (strstr(n, "OLD")) { memcpy(old, b, m); olds = (int)m; } else { memcpy(kept_, b, m); wrote = (int)m; } return (int)m; }
""" + cut("#define COUNT(a)", "#define PAD") + cut("struct part {", "static struct jt_window_info") + cut("static char file[", "static void rect(") + cut("/* ---- words", "/* ---- the screen") + r"""
static char *slurp(const char *f, int *n) { static char b[4][1 << 20]; static int k; char *d = b[k++ & 3]; FILE *h = fopen(f, "rb"); *n = (int)fread(d, 1, (1 << 20) - 1, h); fclose(h); d[*n] = 0; return d; }
static void spit(const char *f, const char *b, int n) { FILE *h = fopen(f, "wb"); fwrite(b, 1, (size_t)n, h); fclose(h); }
static void again(void) { note = 0; wrote = olds = pooled = kept = 0; load(); }
int main(int c, char **v) {
  clock_ = 1775001600 - 7 * 3600; int n; char *p = slurp(v[1], &n); char t[300];
  give = p; glen = n; again(); printf("phone %d %d %d %d %d %d\n", kept, locked, np, nj, nn, nc); save(); spit("back.json", kept_, wrote);
  specs(t, 0, &parts[0]); printf("specs %s\n", t);
  int bad = 0, i; for (i = 0; i < n; i++) { glen = i; again(); if (kept || locked || np != 15 || nj || wrote || (i && (olds != i || memcmp(old, p, (size_t)i)))) bad++; } printf("cut %d %d\n", i, bad);
  for (i = 2; i < c; i++) { give = slurp(v[i], &glen); again(); int w = wrote; if (locked) { adjust(0, 0, ""); save(); } printf("file %s %d %d %d %d\n", strrchr(v[i], '/') + 1, kept, locked, w || (locked && wrote), olds == glen); }
  glen = -5; again(); printf("unread %d %d\n", locked, save()); glen = -2; again(); printf("none %d %d\n", locked, np);
  give = "junk"; glen = 4; wfail = 1; again(); wfail = 0; printf("nocopy %d %d\n", locked, save());
  /* the rules: parts 0 has 6, 1 has 4 */
  glen = -2; again(); parts[0].cost = 1299; add_job("Smith, \"Al\""); add_job("Two"); needs[nn++] = (struct need){0, parts[0].id, 4, -1}; needs[nn++] = (struct need){0, parts[1].id, 9, -1}; needs[nn++] = (struct need){1, parts[0].id, 3, -1};
  jobs[0].at = jobs[1].at = now(); jobs[0].status = SCHEDULED; printf("want %d %d %d\n", wanted(0), wanted(1), due(&jobs[1]));
  advance(0); printf("done %d %d %d %d %d %d\n", jobs[0].status, jobs[0].taken, parts[0].qty, parts[1].qty, nc, needs[0].cost); jobs[0].status = SCHEDULED; advance(0); advance(0); advance(0); printf("once %d %d %d\n", jobs[0].status, parts[0].qty, nc);
  printf("past %s %d %s %s %d\n", past[0].what, past[0].by, past[0].why, past[1].what, past[1].by); advance(1); advance(1); advance(1); printf("second %d %d\n", parts[0].qty, past[0].by);
  parts[0].cost = 5; needs[nn++] = (struct need){1, "00000000-0000-4000-8000-000000000000", 1, -1}; int ym = 2026 * 12 + 2, k = month_csv(ym); spit("month.csv", out, o); printf("rows %d %d\n", k, month_csv(ym + 1)); spit("shelf.csv", out, shelf_csv()); save(); spit("rules.json", kept_, wrote);
  drop_job(0); printf("drop %d %d %d %s\n", nj, nn, needs[0].job, jobs[0].who);
  static const char *const say_[] = {"$12.50", "12,99", ".225", "", "x", "-1", "1.2.3", "7.", "12.345", "99999999999"}; for (i = 0; i < 10; i++) printf("cents %d\n", amount(say_[i], 2));
  /* a long name is cut between letters, and a year of counting keeps the newest changes, through the file's text being taken over */
  glen = -2; again(); for (i = 0; i < 239; i++) t[i] = 'a'; strcpy(t + 239, "\xc3\xa9\xc3\xa9"); add_job(t); needs[nn++] = (struct need){0, parts[0].id, 1, -1}; for (i = 0; i < 3; i++) advance(0); printf("long %d\n", (int)strlen(past[0].why));
  for (i = 0; i < 4000; i++) { adjust(i % 15, i % 30 < 15 ? 1 : -1, "Count"); if (!save()) { printf("nosave %d %s\n", i, note); break; } } printf("year %d %d %d %s %d\n", nc, np, parts[0].qty, past[0].what, past[0].by); spit("year.json", kept_, wrote);
  for (i = 0; i < nc; i++) for (int j = 0; j < i; j++) if (same(past[i].id, past[j].id)) { printf("twice\n"); i = nc; break; }
  for (int s = 1767225600; s < 2147000000 - 90000; s += 86399 * 7) { when(t, 0, s); printf("when %d %s\n", s, t); }
  return 0; }"""
with open(tmp + "/n.c", "w") as f: f.write(native)
b = subprocess.run(["clang", "-w", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-O1", "-o", tmp + "/n", tmp + "/n.c"], capture_output=True, text=True)
if b.returncode: print("FAIL: the shop does not compile on its own\n" + b.stderr[-1500:]); sys.exit(1)
P = json.loads(PHONE); os.mkdir(tmp + "/f")
def vary(f): d = json.loads(PHONE); f(d); return json.dumps(d)
def put(d, k, v): d[k] = v
def lose(d, k): del d[k]
REFUSE = {"junk": "\xff" * 50, "empty-object": "{}", "list": "[]", "after": PHONE + "x", "bad-id": vary(lambda d: put(d["parts"][0], "id", "7")), "no-count": vary(lambda d: lose(d["parts"][3], "quantity")), "bad-status": vary(lambda d: put(d["jobs"][0], "status", "Lost")),
          "count-text": vary(lambda d: put(d["parts"][0], "quantity", "6")), "nul": PHONE.replace("Hinge", "Hi\0ge", 1), "escape": PHONE.replace("Hinge", "\\x", 1), "bad-wind": vary(lambda d: put(d["parts"][0], "wind", "up")), "deep": '{"parts":[],"x":' + "[" * 5000}
LEAVE = {"many-parts": vary(lambda d: put(d, "parts", d["parts"] * 41)), "huge": PHONE[:-1] + " " * 400000 + "}", "many-jobs": vary(lambda d: put(d, "jobs", d["jobs"] * 301)), "silly-count": vary(lambda d: put(d["parts"][0], "quantity", 2000000000))}
TAKE = {"spaced": json.dumps(P, indent=2), "unknown": vary(lambda d: put(d, "crew", [{"a": [1, None, -2.5e9, "x\\"]}])), "nulls": vary(lambda d: put(d["parts"][0], "wire", None)), "old-phone": '{"parts":[{"id":"6F9619FF-8B86-D011-B42D-00C04FC964FF","name":"T","category":"S","quantity":3,"lowStockThreshold":2}],"jobs":[{"id":"8F9619FF-8B86-D011-B42D-00C04FC964FF","customer":"Smith","address":"","detail":"","status":"Scheduled","created":750000000}]}'}
paths = [];
for k, s in {**REFUSE, **LEAVE, **TAKE}.items():
    paths.append(tmp + "/f/" + k); open(paths[-1], "wb").write(s.encode("latin-1") if k == "junk" else s.encode())
open(tmp + "/phone.json", "wb").write(PHONE.encode())
r = subprocess.run([tmp + "/n", tmp + "/phone.json", *paths], capture_output=True, cwd=tmp); out = r.stdout.decode(errors="replace"); by = lambda w: [l.split(" ", 1)[1] for l in out.splitlines() if l.startswith(w + " ")]
check("it runs clean under ASan and UBSan", r.returncode == 0, r.stderr.decode(errors="replace")[:900])
if fails: sys.exit(1)
def flat(d):   # dates to the second, sizes as numbers
    return [sorted((k, round(v) if k in ("created", "scheduled", "completed", "date") else json.dumps(v, sort_keys=True)) for k, v in x.items()) for l in ("parts", "jobs", "history") for x in d[l]]
load = lambda f: json.load(open(os.path.join(tmp, f), encoding="utf-8")); x, y = flat(P), flat(load("back.json"))
near = lambda a, b: a == b or (isinstance(a[1], int) and a[0] == b[0] and abs(a[1] - b[1]) <= 1)
check("the phone's file reads in whole", by("phone") == ["1 0 15 2 2 1"], by("phone"))
check("and goes back out with nothing lost", len(x) == len(y) and all(len(a) == len(b) and all(near(i, j) for i, j in zip(a, b)) for a, b in zip(x, y)), [(a, b) for a, b in zip(x, y) if a != b][:2])
check("a spring's size reads as the phone writes it", by("specs") == ['.225 x 1.75" ID x 24" x LH'], by("specs"))
check("a file cut short anywhere is refused and kept", by("cut") == ["%d 0" % len(PHONE.encode())], by("cut"))
files = {l.split()[0]: l.split()[1:] for l in by("file")}
check("a broken file is refused whole and kept as STOCK.OLD", all(files[k] == ["0", "0", "0", "1"] for k in REFUSE), {k: files[k] for k in REFUSE})
check("a file with more than fits is left alone, and never written over", all(files[k] == ["0", "1", "0", "0"] for k in LEAVE), {k: files[k] for k in LEAVE})
check("an older file, a spaced one and one with things this does not know all read", all(files[k][:3] == ["1", "0", "0"] for k in TAKE), {k: files[k] for k in TAKE})
check("a card that will not read, or will not keep the copy, is never written to", (by("unread"), by("none"), by("nocopy")) == (["1 0"], ["0 15"], ["1 0"]), (by("unread"), by("none"), by("nocopy")))
check("today's load is what the scheduled jobs need", by("want") == ["4 9 0"], by("want"))
check("a finished job takes its parts, never below nothing, and keeps their cost", by("done") == ["3 1 2 0 2 1299"], by("done"))
check("and takes them once", by("once") == ["4 2 2"], by("once"))
check("the history has what was really taken", by("past") == ['Torsion Spring .250 x 30" -4 Job: Two Torsion Spring .225 x 24" -4'] and by("second") == ["0 -2"], (by("past"), by("second")))
check("a job taken off takes only its own parts with it", by("drop") == ['1 2 0 Smith, "Al"'], by("drop"))
check("money is read as the phone reads it", by("cents") == ["1250", "1299", "23", "-1", "-1", "-1", "-1", "700", "1235", "-1"], by("cents"))
check("a long name is cut between letters", by("long") == ["244"], by("long"))
check("four thousand counts keep the newest 1500, each with its own id", by("year") == ["1500 15 6 Bottom Bracket Pair 1"] and "nosave" not in out and "twice" not in out and len(load("year.json")["history"]) == 1500, (by("year"), by("nosave"), "twice" in out))
bad = [l for l in by("when") if l.split(" ", 1)[1] != time.strftime("%a %b ", time.gmtime(int(l.split()[0]) - (25200 if int(l.split()[0]) >= 1772964000 else 28800))) + (lambda g: "%d, %02d:%02d" % (g.tm_mday, g.tm_hour, g.tm_min))(time.gmtime(int(l.split()[0]) - (25200 if int(l.split()[0]) >= 1772964000 else 28800)))]
check("times are Vancouver's", len(by("when")) > 600 and not bad, bad[:3])
month = open(tmp + "/month.csv", encoding="utf-8").read().splitlines(); shelf = open(tmp + "/shelf.csv", encoding="utf-8").read().splitlines()
check("the accountant's sheet has the cost from the day", by("rows") == ["4 0"] and month[1].endswith(',"Two","Torsion Spring .225 x 24""","Springs",4,12.99,51.96') and month[4].endswith(',"Removed part","",1,,'), month)
models = os.path.join(root, "..", "doorstock", "src", "ios", "BCGD", "Models.swift")
if shutil.which("swiftc") and os.path.exists(models):
    with open(tmp + "/t.swift", "w") as f: f.write("""import Foundation
@main struct T { static func main() { for a in ["back.json", "year.json", "rules.json"] { guard let s = Saved.decode(try! Data(contentsOf: URL(fileURLWithPath: a))) else { print(a, "UNREADABLE"); continue }; print(a, s.parts.count, s.jobs.count, s.history.count)
  if a == "rules.json" { let st = Store(); st.parts = s.parts; try! st.csv.write(toFile: "shelf2.csv", atomically: true, encoding: .utf8); var c = Calendar(identifier: .gregorian); c.timeZone = TimeZone(identifier: "America/Vancouver")!; try! Store.accountantCSV(jobs: s.jobs, parts: s.parts, month: Date(timeIntervalSince1970: 1775001600 - 86400), calendar: c).write(toFile: "month2.csv", atomically: true, encoding: .utf8) } } } }""")
    # its Store saves in the home folder, so it gets one of its own
    b = subprocess.run(["swiftc", "-parse-as-library", models, tmp + "/t.swift", "-o", tmp + "/t"], capture_output=True, text=True); s = subprocess.run([tmp + "/t"], capture_output=True, text=True, cwd=tmp, env={**os.environ, "HOME": tmp, "CFFIXED_USER_HOME": tmp}) if not b.returncode else b
    check("the phone's own code reads what the Pi wrote", s.stdout.split("\n")[:3] == ["back.json 15 2 1", "year.json 15 1 1500", "rules.json 15 2 3"], s.stdout + s.stderr)
    same = lambda a: open(tmp + "/" + a + ".csv", encoding="utf-8").read() == open(tmp + "/" + a + "2.csv", encoding="utf-8").read()
    check("both spreadsheets are the phone's, line for line", not s.returncode and same("shelf") and same("month"), (month, s.returncode))
else: print("  (the phone's own code is not here to ask: ../doorstock and swiftc)")
if fails or os.environ.get("JT_DOORSTOCK_NATIVE"): print(("FAIL: " + "; ".join(fails)) if fails else "PASS (native half only)"); sys.exit(bool(fails))
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="STOCK.JSN"): return mt(card, "mtype", "::JT/" + f).stdout
class Pi:
    def __init__(s, name, card, nic):
        s.log, sock = tmp + "/" + name, tmp + "/" + name + ".q"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        s.sock, s.f = sock, None
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def up(s, *lines):
        if not all(s.wait(l, 60) for l in lines): return False
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(s.sock); s.f = c.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities"); time.sleep(.5)
        return True
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
        for d in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}])
        time.sleep(.25)
    def type(s, t):
        for ch in t.lower(): s.key({' ': 'spc', '.': 'dot', '-': 'minus'}.get(ch, ch))
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")


def run(name, card, look):
    p = Pi(name, card, ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up (%s)" % name, False, p.out()); return
        n = p.open("doorstock"); p.wait("M3c window doorstock first frame", 15, n); time.sleep(.4); look(p, n)
        for _ in range(4): p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app doorstock exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
        check("no name is in the serial log (%s)" % name, not any(w in p.out()[n:].lower() for w in ("smith", "jos", "cable", "langley")), p.out()[n:])
    finally: p.q.kill(); p.q.wait()
def says(p, line, after, secs=5): return p.wait("doorstock: " + line + "\n", secs, after)
def data(card):
    try: return json.loads(kept(card))
    except ValueError: return {"parts": [], "jobs": [], "history": []}
def many(p, k, n):
    for _ in range(n): p.key(k)
def first(p, n):
    check("a new shop starts with the phone's fifteen parts", says(p, "starts with 15", n) and says(p, "page 0", n), p.out()[n:]); p.shot("doorstock")
    m = len(p.out()); p.key("tab"); time.sleep(.3); p.shot("doorstock-parts"); p.type("cable"); ok = says(p, "list 2", m); p.key("right"); ok = ok and says(p, "count 11", m); time.sleep(.3); p.shot("doorstock-cable"); d = data(a)
    check("a part is found and counted, and the card and the history have it", ok and d["parts"][3]["quantity"] == 11 and [(h["delta"], h["reason"]) for h in d["history"]] == [(1, "Count")], (d["history"], p.out()[m:]))
    m = len(p.out()); p.key("tab"); p.type("smith"); p.key("ret"); ok = says(p, "jobs 1", m); p.key("down"); p.type("12 main st"); many(p, "down", 2); p.key("right"); many(p, "down", 2); p.key("ret"); p.type("cable 8"); p.key("ret"); ok = ok and says(p, "needs 1", m); many(p, "right", 11); time.sleep(.3); p.shot("doorstock-job")
    many(p, "down", 2); p.key("ret"); ok = ok and says(p, "status 1", m); p.key("ret"); ok = ok and says(p, "status 2", m); j = (data(a)["jobs"] or [{}])[0]
    check("a job is made, scheduled for nine today and given its parts", ok and j.get("customer") == "smith" and j["address"] == "12 main st" and j["status"] == "Scheduled" and j["scheduled"] + 978307200 == 1774972800 and [x["quantity"] for x in j["parts"]] == [12], (j, p.out()[m:]))
    m = len(p.out()); p.key("esc"); many(p, "tab", 3); ok = says(p, "page 0", m); time.sleep(.3); p.shot("doorstock-today"); p.key("right"); ok = ok and says(p, "status 3", m); time.sleep(.3); d = data(a)
    check("finishing it from Today takes what there was off the shelf", ok and d["parts"][3]["quantity"] == 0 and d["jobs"][0]["stockDeducted"] and (d["history"][0]["delta"], d["history"][0]["reason"]) == (-11, "Job: smith"), (d["jobs"], d["history"], p.out()[m:]))
def again(p, n):
    ok = says(p, "kept 15", n); many(p, "tab", 3); time.sleep(.3); p.shot("doorstock-history"); m = len(p.out()); p.key("tab"); p.key("ret"); ok = ok and p.wait("doorstock: wrote ", 5, m); p.key("down"); m = len(p.out()); p.key("ret"); ok = ok and p.wait("doorstock: wrote ", 5, m); time.sleep(.3); p.shot("doorstock-more")
    check("it is all there after a restart, and both spreadsheets go on the card", ok and b"\"Cable 8' Door\",\"Cables\",0,2," in kept(a, "STOCK.CSV") and b"2026-03-31," in kept(a, "JOBS2603.CSV"), (kept(a, "STOCK.CSV")[:200], kept(a, "JOBS2603.CSV"), p.out()[n:]))
    m = len(p.out()); p.key("down"); p.key("ret"); time.sleep(.4); q = data(a)["parts"][3]["quantity"]; p.key("ret"); ok = says(p, "parts 15", m); time.sleep(.3); d = data(a)
    check("starting the shelf again asks twice, and keeps the jobs", ok and q == 0 and d["parts"][3]["quantity"] == 10 and len(d["jobs"]) == 1, (q, d["parts"][3:4], p.out()[m:]))
def phone(p, n):
    ok = says(p, "kept 15", n); p.shot("doorstock-phone"); p.key("right"); ok = ok and says(p, "status 3", n); time.sleep(.3); d = data(b)
    check("the phone's own backup opens, and its job is finished here", ok and d["jobs"][0]["customer"] == P["jobs"][0]["customer"] and d["jobs"][0]["detail"] == P["jobs"][0]["detail"] and d["parts"][0]["quantity"] == 4 and d["parts"][0]["wire"] == .225 and len(d["history"]) == 2, (d["jobs"], p.out()[n:]))
def broken(p, n):
    ok = says(p, "starts with 15", n); p.shot("doorstock-broken"); p.key("tab"); p.key("right"); ok = ok and says(p, "count 11", n); time.sleep(.3)
    check("a broken file is kept as STOCK.OLD and it starts again", ok and kept(c, "STOCK.OLD") == b"\xff" * 4000 and len(data(c)["parts"]) == 15, p.out()[n:])
a, b, c = (tmp + "/%s.img" % x for x in "abc"); open(tmp + "/junk", "wb").write(b"\xff" * 4000)
for x in (a, b, c): build_card(x, False); mt(x, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
mt(b, "mcopy", tmp + "/phone.json", "::JT/STOCK.JSN"); mt(c, "mcopy", tmp + "/junk", "::JT/STOCK.JSN")
run("a", a, first); run("again", a, again); run("b", b, phone); run("c", c, broken)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Doorstock counts the shelf, runs the jobs, and shares the phone's own file")
