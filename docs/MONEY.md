# Joshua Tree Money

How Joshua Tree would make money, and what it costs to run. It makes none yet. Real numbers say real; everything else is
an estimate or an open question, and says so. Refreshed 2026-12-26 (30.57.0). The long plan this replaces, with the bill of
materials and the scenarios, is in git: `git show 7b7936e6^:MONEY.md` (dropped in 3.8.5).

## In one paragraph

The OS and its apps are free, Apache 2.0, forever. The money is the computer: one box with a Raspberry Pi 4, a screen,
a keyboard, a mouse, a speaker and a mic, Joshua Tree already on it, built, tested and supported. Joshua set the price at
$500 USD on 2026-10-07. The early December 2026 target has passed. Nothing is for sale, nobody has paid, and there is no
checkout on the landing page or in this repo.

## Where it stands (real, 2026-12-26)

| What | State |
|---|---|
| The computer on a desk | A Pi 4 with a shop keyboard, mouse and display. Joshua, 2026-12-26: it works pretty well |
| The OS | Desktop, every core, the GPU, Wi-Fi, Bluetooth, USB sticks, updates from Settings, most of Joshua's own apps |
| No Mac needed | Since 16.0.0: Samantha, speech and updates go over the Pi's own HTTPS |
| Our own keyboard and mouse | Nimbus, drawn in `docs/hardware/`. Never printed |
| The kit | Drawn, not built for sale. No parts batch bought |
| The waitlist | 2 entries in the `WAITLIST` store (Cloudflare KV), counted 2026-12-26. Not checked that they are real people |
| The demand gate | 50 on the waitlist before any parts money is taken (a planning guess, set 2026-10-08). Not met |

## What it costs to run

| Line | Amount | Real or open |
|---|---|---|
| Cloudflare Workers Paid (the Worker behind the landing page, the demo's proxy and the apps' feeds) | $5 USD a month base | real, since 2026-11-21. Shared with Turing and Kernel on one account, so the AI quota is shared too |
| Workers AI and requests past the included amount | no number yet | open: read it from Cloudflare's usage page each month |
| GitHub Actions (the suite, landing shots, releases) | $0 | real: a public repo on GitHub's own runners |
| The jaybulb.com domain | no number yet | open: shared with Joshua's other sites |
| Samantha's voice (ElevenLabs, through Turing) | no number yet | open: billed on Turing's side |
| Data the apps read (USGS, Environment Canada, the US Weather Service, Open-Meteo, Yahoo quotes) | $0 | real: public feeds with no key |

## The kit, unit by unit (estimates)

| Part | USD |
|---|---|
| Raspberry Pi 4, 4 GB | about 100 (list price after April 2026's memory rises; check before buying) |
| Screen | about 60 |
| Keyboard and mouse, shop ones | about 30 (Nimbus's own parts are not priced yet) |
| Speaker and mic, card, power supply | about 35 |
| Case, bolts | 16 to 82 (printed at home, or by a service) |
| Card fees, shipping | 30 to 40 |
| **Total before hours** | **about 270 to 350** |

At $500 that leaves about $150 to $230 a unit for building, testing and answering the person who bought it. None of these
is a quote.

**The retail check (2026-12-26).** Raspberry Pi's own keyboard computer, the Pi 500 Desktop Kit, is $200 with a mouse,
card, cable and power, and no screen. So a buyer can put a Linux computer together for under $300. Our $500 has to be the
computer itself: our system, our keyboard and mouse, finished, working the moment it is plugged in, and a person to write to.
Parts alone will not sell it. (Joshua Tree does not run on a Pi 500; that is a Pi 5 inside.)

## Selling it like a Macintosh

The 1984 Macintosh was sold as one whole computer anyone could sit down at, not as a pile of parts. Same here.

| In 1984 | Here | Have it? |
|---|---|---|
| Screen, keyboard and mouse came together | The Neo Kit with Nimbus: plug in the power and it is on | Kit and Nimbus drawn, not built |
| It said hello on stage | The first boot says hello out loud and shows what to try | To build |
| One film people remembered | 30 seconds, no cuts, real hardware: box, power, desktop, a question to Samantha | To shoot. The films so far are screen captures |
| Test Drive a Macintosh: take one home overnight | Try it in the browser on the site | The demo is there |
| A manual people kept | The book (`docs/book/`), printed, in the box | Written, not printed |
| Schools bought in batches | One unit each to a coding club, a school and a makerspace, and ask what broke | Not started |
| One launch day | One date, after the gate: the film, Show HN (Joshua writes it himself), Product Hunt, r/raspberry_pi, r/osdev | Not started |

**The line:** a whole computer with its own system, written from scratch, that you can read.
Say what it is not, up front: not a Mac or Windows replacement, and its browser runs no JavaScript. Use our own words and
names in ads, never Apple's.

**Next, in order:**

1. Finish one unit that looks like the product: the Pi, the screen, a case, a clean desk.
2. Print Nimbus's fit test, then Nimbus.
3. Film the 30 seconds and take three photos.
4. Put them at the top of the landing page with the waitlist, and tell people.
5. At 50 real names, do the costs below, then a checkout.

## Before any money changes hands

1. **The demand gate.** 50 real addresses on the waitlist.
2. **Costs under the price.** Real quotes for the screen and case, one carrier quote to a US address, and an answer on
   certification (FCC and CE for a sold device).
3. **Then a checkout.** Only after 1 and 2. No deposits before the gate.

## What would change the plan

- The Pi 4 board or power supply priced high enough that $500 leaves no room for support: raise the price or cut the
  screen.
- A waitlist that stays near zero after a real launch (a Show HN, a video): keep the OS free and drop the box.
- Certification costs that a small batch cannot carry: sell it as a kit of parts with the card, not a finished device.

*Refreshed 2026-12-26: the computer works on a desk; Pi 4 and Pi 500 prices checked; a plan to sell it as one computer;
waitlist counted. Next: the finished unit and its film.*
