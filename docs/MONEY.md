# Joshua Tree Money

How Joshua Tree would make money, and what it costs to run. It makes none yet. Real numbers say real; everything else is
an estimate or an open question, and says so. Refreshed 2026-12-09 (18.3.1). The long plan this replaces, with the bill of
materials and the scenarios, is in git: `git show 7b7936e6^:MONEY.md` (dropped in 3.8.5).

## In one paragraph

The OS and its apps are free, Apache 2.0, forever. The money is the box: a Raspberry Pi 4 with Joshua Tree on the card,
a screen, a speaker and a mic, built, tested and supported. Joshua set the kit price at $500 USD on 2026-10-07, with a
target of early December 2026. That date has come. Nothing is for sale, nobody has paid, and there is no checkout on the
landing page or in this repo.

## Where it stands (real, 2026-12-09)

| What | State |
|---|---|
| The OS on a real Pi 4 | Ships: desktop, every core, the GPU, Wi-Fi, Bluetooth, USB sticks, updates over the air (18.x) |
| No Mac needed | Since 16.0.0: Samantha, speech and updates go over the Pi's own HTTPS |
| The kit | Drawn (`docs/hardware/`), not built for sale. No parts batch bought |
| The waitlist | 1 address in the `WAITLIST` store (Cloudflare KV), counted 2026-12-09. Not yet checked whether it is a test |
| The demand gate | 50 on the waitlist before any parts money is taken (a planning guess, set 2026-10-08). Not met |
| Price | $500 USD, Joshua's call (2026-10-07). No retail check written down yet |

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

The old plan's table still holds its shape: the known lines (screen about $60, speaker and mic about $15, card about
$10, a printed case $9 at home or $40 to $75 from a service, bolts about $7, card fees about $15, shipping $15 to $25)
add to roughly $130 to $210 before the board, the power supply and the hours to build and test one. The board and power
supply are still the biggest missing numbers, so the margin is "probably wide, not known." None of these is a quote.

## Before any money changes hands

1. **The retail check.** Price a Pi 4 kit at one ordinary shop (board, card, USB-C power, stock case) and write it here.
   A buyer will do this sum, so the $500 has to name what it buys beyond parts: built, tested, the OS on it, a person to
   write to when it breaks.
2. **The demand gate.** 50 real addresses on the waitlist. Check the one there now is not a test.
3. **Costs under the price.** The board and power supply at retail, one print quote for the case, one carrier quote to
   a US address, and an answer on certification (FCC and CE for a sold device).
4. **Then a checkout.** Only after 1 to 3. No deposits before the gate.

## What would change the plan

- The Pi 4 board or power supply priced high enough that $500 leaves no room for support: raise the price or cut the
  screen.
- A waitlist that stays near zero after a real launch (a Show HN, a video): keep the OS free and drop the box.
- Certification costs that a small batch cannot carry: sell it as a kit of parts with the card, not a finished device.

*Refreshed 2026-12-09: the target date passed with nothing for sale; real running costs written down; the waitlist
counted. Next: the retail check and whether the one address is real.*
