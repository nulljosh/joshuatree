#!/usr/bin/env python3
"""Draws docs/timeline.svg: Joshua Tree's major versions, first boot to now, then what is next (18.3.1). The same desktop
colours, type and 420 px phone width as docs/architecture.svg (tools/gen/map.py), through tools/gen/svgkit.py. Not stamped
with VERSION, so a point release leaves it alone: add a row when a major ships, and move a "next" row up when its gate passes."""
from svgkit import Pic, M, S, R, T, TOK

WALL, WIN, WRULE, ON, ONMUT = TOK['wallpaper'], TOK['window-body'], TOK['window-rule'], '#ffffff', TOK['dock-label']

SHIPPED = [   # (date, version, what it brought): docs/ROADMAP.md's Shipped list, and git log on main for 1.0 and 2.0
    ('Aug 31', 'Day one', 'a kernel that boots to a shell'),
    ('Sep 8', '1.0', 'the first release: a phone shape, touch'),
    ('Oct 3', '2.0', 'every app its own protected program'),
    ('Oct 12', '3.0', 'hold it: the desktop on a real Pi 4'),
    ('Oct 18', '4.0', 'many windows'),
    ('Oct 26', '5.0', 'talk to it: Samantha answers out loud'),
    ('Oct 26', '6.0', 'yours: accounts, home folders, backups'),
    ('Oct 29', '7.0', 'online: Wi-Fi, Mail, a Bluetooth keyboard'),
    ('Nov 1', '8.0', 'build things: an SDK, apps built on the Pi'),
    ('Nov 2', '9 to 13', 'the kit, languages, a laptop, Bluetooth'),
    ('Nov 30', '14.0', "the Pi's GPU draws the screen"),
    ('Dec 2', '15.0', 'a 64-bit PC through UEFI'),
    ('Dec 7', '16.0', 'on its own: no Mac needed'),
    ('Dec 9', '17.0', 'every core'),
    ('Dec 9', '18.0', 'your files anywhere'),
    ('Dec 10', '19.0', 'any screen: two monitors, sharp at 2x'),
    ('Dec 10', '20.0', 'themes: six looks in Settings'),
    ('Dec 10', '21.0', 'a smooth desktop'),
    ('Dec 10', '22.0', 'a network you can lean on'),
    ('Dec 10', '23.0', 'ports: Lua runs its own tests'),
    ('Dec 10', '24.0', 'locked memory: pledge, unveil, ASLR'),
    ('Dec 11', '25.0', 'verified boot: jtboot, one try, rollback'),
    ('Dec 11', '26.0', 'a real browser, part one: drawn like Chrome'),
    ('Dec 19', '27.0', 'a real browser, part two: real sites'),
    ('Dec 19', '28.0', 'sound in and out: stereo, a microphone'),
    ('Dec 19', '29.0', 'Samantha answers with no network'),
    ('Dec 19', '30.0', 'she hears on the device'),
    ('Dec 28', '40.0', 'talk first: every app by voice'),
]
NEXT = [
    ('41', 'Docs'),
    ('42', 'Sheets'),
]

W = 420
p = Pic(W)
p.strip(0)
p.text(M, 58, 'Joshua Tree, so far', 26, ON, weight=700, face='Tree Sans Display')
import datetime
def _day(d): return datetime.date.fromisoformat('2026-%02d-%02d' % (['Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'].index(d.split()[0]) + 1, int(d.split()[1])))
_majors = int(float(SHIPPED[-1][1])) - 9   # the newest row's major, less 31 to 39, which never had a release of their own
_days = (_day(SHIPPED[-1][0]) - _day(SHIPPED[0][0])).days
_ONES = 'zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen'.split()
_TENS = {2: 'twenty', 3: 'thirty', 4: 'forty'}
def _words(n): return _ONES[n] if n < 20 else _TENS[n // 10] + ('-' + _ONES[n % 10] if n % 10 else '')
p.text(M, 84, '%s majors in %d days, 2026.' % (_words(_majors).capitalize(), _days), 15, ONMUT)

LX = M + 8                    # the line the dots sit on
DX, VX = M + 28, M + 92       # date column, version and words column
ROW, GAP = 44, 28
top = 120
end = top + len(SHIPPED) * ROW + GAP + (len(NEXT) - 1) * ROW   # the last dot's row
p.add(f'<path d="M{LX} {top + 9}V{end + 9}" stroke="{ON}" stroke-opacity=".45" stroke-width="2"/>')   # first, so the dots sit on it
y = top
for date, ver, what in SHIPPED:
    p.add(f'<circle cx="{LX}" cy="{y + 9}" r="6" fill="{ON}"/>')
    p.text(DX, y + 14, date, 13, ONMUT)
    p.text(VX, y + 14, ver, 15, ON, weight=700)
    p.text(VX, y + 33, what, 13, ONMUT)
    y += ROW
p.text(DX, y + 14, 'Next', 13, ONMUT, weight=700)
y += GAP
for ver, what in NEXT:
    p.add(f'<circle cx="{LX}" cy="{y + 9}" r="5" fill="{WALL}" stroke="{ON}" stroke-width="2"/>')   # hollow: not shipped
    p.text(VX, y + 14, ver, 15, ON, weight=700)
    p.text(VX, y + 33, what, 13, ONMUT)
    y += ROW
y += S[8]
p.text(M, y + 4, 'Drawn by tools/gen/timeline.py.', 13, ONMUT)
p.save('docs/timeline.svg', y + 4 + M, bg=WALL)
