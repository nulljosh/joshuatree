#!/usr/bin/env python3
"""Draws docs/architecture.svg: Joshua Tree at a glance, three panels (where it runs, the layers, talking to Samantha). 13.21.3 cut
it from seven panels and 2092 px to these, so the README stays short. The app count is read from landing/progress.svg. Colours, spacing, radii
and type come from the brand kit's tokens (docs/brand/tokens.css) through tools/gen/svgkit.py, so the map cannot drift. 15.9.2: drawn in
the desktop's own colours, the flat Blue wallpaper with cream window cards, and stamped with VERSION so every release bumps it.
15.11.0: 420 wide with 13 px and up, two lines a row, so it reads on a phone (the README shows it at 560)."""
import re, os
from svgkit import Pic, ROOT, M, S, R, PAPER, INK, MUT, RULE, CARD, T, G, TOK

WALL, WIN, WRULE, TRAY, ON, ONMUT = TOK['wallpaper'], TOK['window-body'], TOK['window-rule'], TOK['dock-tray'], '#ffffff', TOK['dock-label']
VERSION = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'VERSION')).read().strip()

W = 420
p = Pic(W)
IW = W - 2 * M                                    # inner width
BODY, NAME = 13, 15

def box(x, y, w, h, a, b, kind='core'):
    fill = {'core': f'fill="{WIN}" stroke="{WRULE}"', 'host': f'fill="{WIN}" stroke="{WRULE}"',
            'new': f'fill="{WIN}" stroke="{T}" stroke-width="2"'}[kind]
    p.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{R[8]}" {fill}/>')
    p.text(x + w / 2, y + h / 2 - 3, a, NAME, INK, 600, 'middle')
    p.text(x + w / 2, y + h / 2 + 15, b, BODY, MUT, anchor='middle')

def sec(y, icon, t):
    """A section head: its pixel icon and its name. Returns where the section's body starts."""
    p.icon(M, y, icon)
    p.text(M + 24 + S[12], y + 18, t, 18, ON, weight=700)
    return y + 24 + S[16]

def row(y, a, b, fill=None):
    """One full-width card: a name, and under it one line about it."""
    p.add(f'<rect x="{M}" y="{y}" width="{IW}" height="54" rx="{R[8]}" fill="{fill or WIN}" stroke="{WRULE}"/>')
    p.text(M + S[16], y + 23, a, NAME, weight=600)
    p.text(M + S[16], y + 42, b, BODY, MUT)
    return y + 54

def down(y, hand):
    p.add(f'<path d="M{M + 28} {y + 2}v{S[16] - 4}" stroke="{ON}" stroke-width="1.5" marker-end="url(#a)"/>')
    if hand: p.text(M + 40, y + 15, hand, BODY, ONMUT)
    return y + S[16] + 4

def note(y, s): p.text(M, y + 14, s, BODY, ONMUT); return y + 20

svg = open(os.path.join(ROOT, 'landing', 'progress.svg')).read()
APPS = re.findall(r'data-apps="(\d+)"', svg)[-1]

p.strip(0)
p.text(M, 58, 'Joshua Tree at a glance', 26, ON, weight=700, face='Tree Sans Display')
p.text(M, 84, 'A computer that knows what you want before you ask,', 15, ONMUT)
p.text(M, 104, 'and keeps it on your machine.', 15, ONMUT)

y = sec(132, 'screen', 'Where it runs')
bw = (IW - S[16]) / 2
for i, (a, b, k) in enumerate([('Raspberry Pi 4', 'the real board', 'new'), ('Real PC', '32 or 64-bit, from USB', 'host'),
                               ('QEMU', 'dev and CI', 'host'), ('Browser', 'the landing page', 'host')]):
    box(M + i % 2 * (bw + S[16]), y + i // 2 * (56 + S[12]), bw, 56, a, b, k)
y += 2 * 56 + S[12] + S[32]

y = sec(y, 'stack', 'The layers')
y = note(y, 'The same in all four. Each talks only to the one under it.') + S[8]   # 18.3.1: refreshed for 16 to 18
y = down(row(y, 'Apps', f'{APPS} apps, each walled off: one crash stays one'), 'asks by system call')
y = down(row(y, 'Desktop', 'windows, dock, Spotlight, a second screen'), 'draws off-screen, then shows it')
y = down(row(y, 'Kernel', 'every core awake; threads, sockets, files'), 'drives the parts')
y = row(y, 'Drivers', 'GPU, input, Wi-Fi, Bluetooth, SD, USB sticks, sound') + S[8]
y = row(y, 'The machine', 'a Pi 4, a PC, or QEMU pretending to be one', TRAY) + S[8]
y = note(y, 'Online, from the machine itself, no Mac: Turing (her brain),')
y = note(y, 'ElevenLabs (her voice), and a Cloudflare Worker for')
y = note(y, 'prices, weather, earthquakes and warnings.')
y = note(y, 'Offline, Samantha hears and answers from the card.') + S[32]

y = sec(y, 'talk', 'Talking to Samantha')
for i, (a, b) in enumerate([('You type or say', '"call Mom at 5"'), ('Turing', 'picks the tool'), ('Joshua Tree', 'does it'), ('She answers', 'out loud, with her face')]):
    y = row(y, a, b)
    if i < 3: y = down(y, '')
y += S[16]
p.text(M, y + 4, f'Joshua Tree {VERSION}. Drawn by tools/gen/map.py.', BODY, ONMUT)
p.save('docs/architecture.svg', y + 4 + M, bg=WALL, arrow=ON)

# The README's version and license badges, as files here: GitHub's image proxy gives up on shields.io when it is slow, and then
# every badge shows as a broken image. Same size, font and greys as GitHub's own checks badge beside them. (w: text widths at 11 px)
def badge(name, a, aw, b, bw, fill):
    w = aw + bw + 24
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="20" role="img" aria-label="{a}: {b}"><title>{a}: {b}</title>'
           f'<rect width="{w}" height="20" rx="3" fill="{fill}"/><path d="M3 0h{aw + 9}v20H3a3 3 0 0 1-3-3V3a3 3 0 0 1 3-3z" fill="#24292e"/>'
           f'<g fill="#fff" font-family="DejaVu Sans,Verdana,Geneva,sans-serif" font-size="11"><text x="6" y="14" textLength="{aw}">{a}</text>'
           f'<text x="{aw + 18}" y="14" textLength="{bw}">{b}</text></g></svg>\n')
    open(os.path.join(ROOT, 'docs', 'brand', f'badge-{name}.svg'), 'w').write(svg)
badge('version', 'version', 42, VERSION, sum(4 if c == '.' else 7 for c in VERSION), '#0062cc')
badge('license', 'license', 38, 'Apache 2.0', 62, '#0062cc')
