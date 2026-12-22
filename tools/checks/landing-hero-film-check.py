#!/usr/bin/env python3
"""The landing is one film, not a wall of clips (26.27.1). Joshua: "landing page is getting bloated. remove the gifs, make the
hero background demo all of the gifs themselves ... it's just one video demo".

30.0.2, Joshua: "landing page screenshots should be gifs". So the page's three windows (Samantha, Blackcomb, Depths) move, as
silent loops of a few seconds cut by tools/film/build.py, and no more than those three.

30.22.4, Joshua: "Add her talking to the demo, and trailer, too." Her window can be heard: a Hear her button plays the same window with
its sound (video#sam-says, samantha-says.mp4), in the loop's place. It is no new window: hidden, and not fetched, until the button.

Fails when the page has any video besides the hero's film, the trailer, those three and her spoken one, when the film or its stills are missing or too
heavy, when a cue (the app's name in the hero's prompt) is not in the film's running order (tools/film/hero.py, CUES) or
names an app the system calls something else, when the film is shorter than its last cue, or when an app has changed since
its scene was filmed (landing/hero/sources.json).
Fix a stale scene: python3 tools/film/hero.py film DIR SCENE (or pc DIR SCENE), then hero.py cut DIR: only that scene is new.
Usage: tools/checks/landing-hero-film-check.py [--record]   (from anywhere; --record: the change cannot alter the picture)"""
import ast, hashlib, json, os, re, struct, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
at = lambda *p: os.path.join(ROOT, *p)
read = lambda *p: open(at(*p), encoding="utf-8").read()
html, tool, fails = read("landing/index.html"), read("tools/film/hero.py"), []

# the running order and which file draws each scene, straight from the tool's source: it needs Pillow and QEMU, this does not
tree = ast.parse(tool); ns = {"os": os, "ROOT": ROOT, "hashlib": hashlib}
for node in tree.body:
    if (isinstance(node, ast.Assign) and getattr(node.targets[0], "id", "") == "CUES") or (isinstance(node, ast.FunctionDef) and node.name in ("sources", "digest")):
        exec(compile(ast.Module([node], []), "hero.py", "exec"), ns)
CUES = ns["CUES"]
book = at("landing/hero/sources.json")
if "--record" in sys.argv:
    json.dump({s: ns["digest"](s) for s, _ in sorted(CUES)}, open(book, "w"), indent=2); sys.exit(0)

WINDOWS = ("samantha-offline", "app-blackcomb", "app-depths", "windows")
videos = re.findall(r"<video\b[^>]*>", html)
extra = [v[:90] for v in videos if 'id="hero-film"' not in v and "joshua-tree-ad" not in v and "poster=\"joshua-tree-ad" not in v]
extra = [v for v in extra if not any(f'src="{w}.mp4"' in v for w in WINDOWS)]
for w in WINDOWS:
    tag, p = [v for v in videos if f'src="{w}.mp4"' in v], at("landing", w + ".mp4")
    if len(tag) != 1 or any(k not in tag[0] for k in (" muted", " loop", " playsinline", 'preload="none"', f'poster="{w}.webp"')): fails.append(f"{w} is not one silent loop with a still behind it")
    elif not os.path.exists(p) or os.path.getsize(p) > 2500 * 1024: fails.append(f"landing/{w}.mp4 is missing or over 2500 KB")
says = [v for v in videos if 'id="sam-says"' in v]; extra = [v for v in extra if 'id="sam-says"' not in v]
if len(says) != 1 or any(k not in says[0] for k in (" hidden", " playsinline", 'preload="none"')) or any(k in says[0] for k in (" autoplay", " src=")): fails.append("her spoken window (video#sam-says) is not one hidden video that waits for its button")
for w in ("samantha-says", "samantha-says-phone"):
    if not os.path.exists(at("landing", w + ".mp4")) or os.path.getsize(at("landing", w + ".mp4")) > 600 * 1024: fails.append(f"landing/{w}.mp4 is missing or over 600 KB")
    elif b"mp4a" not in open(at("landing", w + ".mp4"), "rb").read(): fails.append(f"landing/{w}.mp4 has no sound: it is the clip her voice is heard in")
    if f"'{w}'" not in html: fails.append(f"the page never plays {w}.mp4")
if 'id="sam-hear"' not in html: fails.append("her window has no Hear her button")
if sum('id="hero-film"' in v for v in videos) != 1: fails.append("the hero has no film (video#hero-film)")
if extra: fails.append(f"{len(extra)} more videos on the page; the hero's film shows every app: {extra[0]}")
if "shots/app-" in html or os.path.isdir(at("landing/clips")): fails.append("the wall of app clips is back")

def seconds(path):   # mvhd's duration, read without ffprobe
    b = open(path, "rb").read(); i = b.find(b"mvhd"); v = b[i + 4]
    scale, length = struct.unpack(">II", b[i + 16:i + 24]) if v == 0 else struct.unpack(">IQ", b[i + 24:i + 36])
    if b.find(b"moov") > b.find(b"mdat"): fails.append(os.path.basename(path) + " does not start playing until it has all come down (no faststart)")
    return length / scale
LIMIT = {"demo.mp4": 9000, "demo-phone.mp4": 5000, "desktop.webp": 260, "desktop-phone.webp": 120}   # KB
long = {}
for name, cap in LIMIT.items():
    p = at("landing/hero", name)
    if not os.path.exists(p): fails.append(f"landing/hero/{name} is missing"); continue
    kb = os.path.getsize(p) // 1024
    if kb > cap: fails.append(f"landing/hero/{name} is {kb} KB, over {cap}")
    if f"hero/{name}" not in html: fails.append(f"the page never uses hero/{name}")
    if name.endswith("mp4"):
        long[name] = seconds(p); v = hashlib.sha256(open(p, "rb").read()).hexdigest()[:10]
        if f"hero/{name}?v={v}" not in html: fails.append(f"hero/{name} is a new film at an old address, so browsers keep the one they have: its ?v= should be {v} (hero.py cut writes it)")

cues = json.loads((re.search(r"data-cues='([^']*)'", html) or [0, "[]"])[1])
if [t for _, t in cues] != [t for _, t in CUES]: fails.append("the page's cues are not the film's running order: python3 tools/film/hero.py cut DIR writes them")
for name, s in long.items():
    if cues and s < cues[-1][0] + 1: fails.append(f"{name} is {s:.0f} s long and its last cue is at {cues[-1][0]:.0f} s")
if len(long) == 2 and abs(long["demo.mp4"] - long["demo-phone.mp4"]) > .5: fails.append("the phone's film is not the same length, so its cues are off")

real = {n.lower() for n, _ in re.findall(r'^    \{"([^"]+)", user_(\w+),', read("kernel/ring3app.c"), re.M)} | {"blackcomb", "samantha"}
real |= {n.lower() for n in re.findall(r'"([^"]+)"', re.search(r"const char \*spot_name\(.*", read("arch/arm64/keys.c"))[0])}   # 30.17.2: and the Pi's own, as Spotlight calls them (Vancouver Vice)
for scene, text in CUES:
    verb, _, name = text.partition(" ")
    if verb in ("open", "play", "ask") and name not in real: fails.append(f"the prompt says {text!r}, and the system has no app of that name")

have = json.load(open(book)) if os.path.exists(book) else {}
for scene, _ in CUES:
    if have.get(scene) != ns["digest"](scene): fails.append(f"{scene} was filmed before {', '.join(ns['sources'](scene)) or 'now'} changed: film it again (see this file's top)")

for f in fails: print("FAIL:", f)
if fails: sys.exit(1)
print(f"PASS: one hero film, {long['demo.mp4']:.0f} s, {len(CUES)} scenes, each as its app is now")
