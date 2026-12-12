# Joshua Tree roadmap

Where it is going, and what has shipped. Open work only. Finished work is in the Shipped list and the GitHub releases. The loop's state and restart prompt are in `docs/LOOP-HANDOFF.md`.

## Roadmap

A freestanding kernel for i386 and the Raspberry Pi 4, no libc.

**Latest**: 26: A real browser.

<!-- NOTE: The **Latest** field is public-facing copy synced to the landing page's h1/eyebrow. Must read as a feature announcement ("Introducing X."), never a changelog line. Update alongside version bumps. tools/gen/inject-landing-headline.sh reads this line automatically. -->

**Model tags**: `[Haiku]` mechanical, known-correct shape. `[Sonnet]` feature work with a clear pattern to follow. `[Opus]` anything where a subtly wrong answer still boots fine: privilege isolation, register and stack layouts, wire-protocol bytes, memory-model changes. `[Joshua]` a design or scope call, not code.

Rules:
- Generated files (VERSION, landing/*) take main's side in a merge, then get regenerated.
- No keys on the public card. Flash only the dev card, and only when Joshua says it is in.
- Every X.0.0 ships a refreshed logo and UI.
- No number in landing or ad copy without a source.

**Tracker**: GitHub issues mirror this file, one checklist issue per area (the `[Later]` and `[Roadmap]` issues) plus the issues named in the version plan. Tick a line when it ships; a line that grows its own thread gets its own issue back.

### Next, in order

1. **The Bluetooth mouse after warm reboots** [Opus]. On the board (2026-12-06) the mouse was gone after a few reboots and the saver stopped. Two causes fit: the radio failed to come back (`FAILED` makes `bt_can_wake()` false, so the saver stays off by design), or the reconnect run gave up after 30 tries. `bt` and `bt status` say which. Dialling forever was tried and dropped (PR 1272): it holds Wi-Fi every minute and stalls rejoin and calendar sync. If it is the radio, the 10 ms `BT_ON` low in bring-up is the first suspect: 15.11.2 powers it off for 500 ms and tries once more when the first Reset goes unanswered (`arm64-bt-check.py`, warm). If the mouse still goes, `bt status` says whether the reconnect run gave up.
2. **16.0.0, on its own** [Opus]. Built: the Mac relay, the PC's Claude app and their checks are gone, and the hosted Samantha (Turing 10.6.0) writes code, reads pages, lists files and builds apps. Released before its board test on Joshua's word (2026-12-07). Left: TESTING.md step 49 on the board. The test card says 16.0.0, and `update` takes only a higher number, so that card needs 16.0.1 or one more flash.
3. **17.x, every core takes apps** [Opus]. 17.0.0 shipped the gate in QEMU. Next: the PC's cores take app threads (their own GDT, TSS and LAPIC timer, a lock around syscalls), per-core run queues, then `smp test` on the board.
4. **A 64-bit libjt** [Opus], so the ring-3 apps run on the PC (slice 4b).
5. **Benchmarks in CI** [Sonnet]. Record `tools/bench.sh` and `perf` each release, fail a PR that slows one by more than 10%.
6. **Tracker hygiene** [Haiku]. Labels by area and size, and a pinned good-first-issue list (Asterinas and Managarm do this; their trackers stay readable at thousands of issues).
7. **Our apps, kept current** [Opus]. Copies of Joshua's apps went stale (Epiphany sat 447 commits behind). 16.2.1: `tools/apps-upstream.json` and `tools/app-drift.py` name the stalest copy. 16.3.0: Epiphany's Simulator became Autopilot, the real app's SSO-or-BIL rule from `/api/trend`. 16.4.0: Keyrate scores by the real app's own vectors and shows the five worst keys. 16.5.0: Toroid's six named patterns and speed, caught up. 16.6.0: Keyrate's real words and quotes. 18.3.0: Keyrate's drill, 25 words for the keys you miss. 18.4.0: Epiphany's price and move alerts, a menu bar notice on the Pi. 18.5.0: Keyrate's lessons, home row first, the next key and its finger shown. 18.6.0: Epiphany's map as a list, the past day's earthquakes near the machine on the Situation tab. 18.7.0: the weather warnings in effect there, Environment Canada's or the US Weather Service's, worst first. Next: the map's wildfires. 18.8.0: Keyrate's lengths, 15, 30 or 60 seconds or 25 or 50 words, a best for each. 18.9.0: its punctuation and numbers. 18.10.0: its 200 list. 18.11.0: your own text, pasted. 18.11.1: Epiphany's fired alerts show in its own window, since Epiphany is in the PC build only and that kernel has no menu bar notices; its try-it steps (TESTING 63 to 65) move to the web demo. Checks: `app-drift-check.py`, `epiphany-alerts-check.py`, `worker-trend-check.mjs`, `keyrate-score-check.py`, `keyrate-drill-check.py`, `keyrate-lesson-check.py`, `keyrate-length-check.py`, `keyrate-punct-check.py`, `keyrate-custom-check.py`, `worker-quakes-check.mjs`, `worker-wxalerts-check.mjs`, `ring3quakes-live-check.py`, `keyrate-words-check.py`, `toroid-life-check.py`.

### Version plan

Where this goes, one major version at a time. 1 to 20 have shipped (see Shipped). 16 to 20 each had a gate: the proof that the major is done. Joshua confirms each number. 21 to 100 follow, each with a gate too.

- **11 to 15, shipped.** 11 a laptop. 12 macOS 27 parity. 13 Bluetooth. 14 graphics: the Pi's V3D draws the desktop. 15 a 64-bit PC: the x86-64 desktop boots through UEFI firmware. Its 15.x steps are still open (see Now).
- **16 On its own, shipped (2026-12-07).** Nothing needs the Mac. Samantha calls the model from the Pi over its own HTTPS, and the Mac relay is deleted. Left: TESTING.md step 49 on the board.
- **17 Every core, shipped (2026-12-09).** Every core wakes on all three ports (15.9.0, x86-64 through UEFI 15.12.1), the Pi's cores 1 to 3 run app threads (8.11.0), and every core shares kernel work behind a lock (16.1.0). Gate passed in QEMU: `smp test` with `-smp 4` on all three ports (`i386-smp-check.py`, the arm64 and x86-64 smp checks). Released on Joshua's word before the board half, as 16 was. 17.1.0: `board` runs the board checks in one word (every core, `smp test`, heat, `gpu test`, `perf`). 17.x: the PC's cores take app threads, per-core run queues, the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks, then `smp test` on the board (issues 1206, 1229).
- **18 Your files anywhere, shipped (2026-12-09).** A USB stick on the Pi's xHCI reads and lists (8.9.0), and since 17.2.0 an app copied onto a stick a Mac formatted runs from it (`stick run NAME`, held to a real Mac-made stick image in `arm64-stick-check.py`). Gate: a stick formatted on a Mac mounts, and an app copied onto it runs. Passed in QEMU; the board half is TESTING.md step 60. Released before it on Joshua's word (`/loop to v20`), as 16 and 17 were. 18.x: writing to the stick, apps as ELF files from disk (issues 1207, 1210), ext4 read-only.
- **19 Any screen, shipped (2026-12-10).** Both HDMI ports, external displays, and every app sharp at 2x. Gate: two monitors on the Pi (board), TESTING.md step 61; released before it on Joshua's word.
- **20 Themes, shipped (2026-12-10).** Three to five whole-system themes in Settings: the colours of the desktop, the dock, the menu bar, windows and every app, picked in one place, with a dark mode by night. Joshua dropped the poster redesign on 2026-12-09 ("no more poster redesign, just themes"); 18.2.0's Poster wallpaper stays as one wallpaper. Gate: Joshua signs off on the desktop, the dock, one app and the login screen in each theme on the board (TESTING.md 70 to 93). In QEMU every kernel-drawn Pi screen paints all six choices (Light, Dark, Auto, Midnight, Graphite, Contrast) and every app paints its light or dark pair (JT_SYS_THEME is one bit), held by `arm64-theme-check.py`. Apps in the named themes themselves (a navy Midnight, a high-contrast Contrast) are 20.x. Released before the board half on Joshua's word (`/loop to version 20`), as 16 to 19 were. 20.x: the board sign-off, more themes, the PC ports.
- **20.0.2, update on a Pi's own screen (2026-12-10).** On a 1080p or 4K screen the desktop left the 16 MiB heap under 6 MiB in one piece, so `update install` said "the image could not be fetched" and a staged kernel could not read itself back. The heap is 32 MiB. `update-live-check.py` runs `update` against the real release at 1080p (update-live.yml). A Pi still on 16.0.0 to 20.0.1 at 1080p flashes once with `tools/flash-pi.sh`.
- **20.0.3, the desktop on this computer (2026-12-10).** `make -C arch/arm64 run-desktop` opens the Pi's 1080p desktop in a QEMU window, with the network and a card kept between runs. `tools/mac-qemu.sh` gets QEMU, ld.lld and mtools onto a Mac with no Homebrew or admin password. Themes QA (`tools/film/qa-themes.py`, `[qa]`) films all six themes; it found a light line under every title bar in Dark and Midnight (the content well stayed cream), so the well is now the theme's. Checked by `arm64-run-desktop-check.py` and `arm64-theme-check.py`.
- **20.1.0, the first step toward 21 (2026-12-10).** Activity, the Pi's task manager (`user/activity_pi.c`): every running app with its CPU, memory, threads, process number and window, the kernel's memory, and End, which ends an app before its next turn (`JT_SYS_PROCS` 419, `JT_SYS_PROC_END` 420). Windows are held as on a Mac: one press on a window behind raises and drags it, and the top edge and its corners resize too. The dock's icons are sharper: an unsharp mask on the 148 px art puts back what the kernel's box filter takes. Apple clang now builds the i386 apps (`JT_DATA` did not apply without `__ELF__`). Checked by `arm64-activity-check.py` and `arm64-windowgrab-check.py`.
- **21 Smooth desktop, shipped (2026-12-10).** A window in front moves by copying its own pixels and composes again only the strip it left and its four corners, every painter clipped to it (`paint_clip`, `win_shift`, `win_uncover`): a 100 px step over three apps at 1080p went from 520 ms to about 27 ms in QEMU. A key shows within one frame: `text.c` keeps every glyph it rasterizes (a 512 KiB cache), and the hi-res blit compares two pixels at a time, so a letter typed in Keyrate reaches the screen in about 12 ms, from 48. Gate passed in QEMU, `arm64-dirtyrect-check.py` (a step under 150 ms, the middle echo under 17 ms); released on Joshua's word (`/loop towards version 30-50`), the board half is TESTING.md step 96. CI's apt steps drop Microsoft's package list, whose 403 failed 20.1.0's deploy. 21.x: windows that keep their own backing store, apps that redraw only what changed.
- **21.1.0, the first step toward 22 (2026-12-10).** TCP that survives a lossy link (`drivers/net.c`'s stream): what we send waits in a ring until it is acknowledged and goes again on a doubling timer or three duplicate ACKs, the SYN goes again, and what arrives past a hole waits in a 64 KiB ring (8 KiB on i386) until the hole fills; SYNs say MSS 1460. `shasum URL` in the Terminal downloads without keeping, and prints the status, size, time and SHA-256. `arm64-lossy-check.py` cables QEMU's card through a relay that drops 5% of TCP segments: 1 MB arrives whole, over http, and over https with LOSSY_TLS=1. QEMU's user network resends a lost segment only after a second, so 1 MB takes about 25 s there. And TLS 1.3 (`arch/arm64/tls13.c`), built from BearSSL's X25519, P-256, AES-GCM, ChaCha20-Poly1305 and HKDF since BearSSL stops at 1.2: tried first on every connection, with the certificate chain checked by the same X.509 engine; a 1.2 server gets BearSSL on a second connection and is remembered. Its session tickets resume the next connection to the same name, which BearSSL never could (Turing's Cloudflare front). `arm64-tls-check.py` proves 1.3 with an RSA-PSS and an ECDSA leaf, and the 1.2 fallback.
- **21.2.0, wired Ethernet and keep-alive (2026-12-10).** PCs get Intel's e1000 (`drivers/e1000.c`), the card most boards and every hypervisor offer, after RTL8139 and NE2000: `e1000-check.py` boots on only that card and makes 72 ring-3 GETs. Keep-alive (`tcp_alive` in `drivers/net.c`): a connection kept for the next `sam` question is checked first, at once if the server already closed it, by a probe if it has been quiet for 5 s, so a dead one costs a probe instead of a whole reply timeout; `arm64-sam-direct-check.py` covers both. GENET, the Pi's own Ethernet, is not in QEMU and waits for a board test.
- **22 A network you can lean on, shipped (2026-12-10).** TCP that survives lost segments (21.1.0), TLS 1.3 tried first with tickets that resume (21.1.0), keep-alive for kept connections and Intel's e1000 on PCs (21.2.0), and downloads that wait out a long loss (22.0.0: a read waits 60 s, as a sender's resend timer doubles when the resend is lost too). Gate, passed in QEMU: `LOSSY_MB=100 LOSSY_TLS=1 arm64-lossy-check.py`, 100 MB through a relay dropping 5% of TCP segments each way (7,492 frames dropped) arrived over TLS 1.3 with the right SHA-256, in 46 minutes, since QEMU's user network waits a second to resend. Left: GENET, the Pi's own Ethernet, which QEMU lacks, on the board.
- **22.1.0, the first step toward 23 (2026-12-10).** Lua 5.4.7 runs on the Pi: `userrun lua FILE` or `userrun lua -e CODE`, its interpreter built unchanged (`third_party/lua`) on `user/libc`, a small C library for ports: stdio, malloc, setjmp, time, and float text that is exact both ways, as Lua's tests check the last digit, with musl's maths (`third_party/musl`). Checks: `libc-float-host-check.py` (60,000 lines against the host's printf and Python) and `arm64-lua-check.py` (20 tests in QEMU). Also: e1000 starts the card once (`net_init` reset it before every fetch, and QEMU then took no frame for a second), and a ring-3 fetch holds the connection for its whole call (`http_claim`), as the desktop's weather fetch could take it in between and fail one GET in 72.
- **23 Ports, shipped (2026-12-10).** Programs written for other systems now build unchanged on the Pi: `user/libc` is a small C library (stdio, malloc, setjmp, time, exact float text) with musl's maths, and Lua 5.4.7 is the first (22.1.0). For its tests the Pi's files grew up: `drivers/fat.c` finds files by their long names, an open holds 64 KB and there are 32 descriptors, two descriptors on one file see each other's writes, an empty file opens, and an app's stack is 1 MiB. Gate, passed in QEMU: Lua's own test suite, `all.lua` in its portable and soft modes, ends "final OK !!!" (`arm64-lua-suite-check.py`). Its full mode wants more than an app's 27 MiB heap.
- **23.1.0, the first step toward 24 (2026-12-10).** Pledge and unveil on the Pi, after OpenBSD's: an app promises the kinds of call it will still make (`jt_pledge`, `JT_PLEDGE_*`) and the kernel ends it on any other, before the call runs; `jt_unveil` names the only paths it may see, with r, w and c perms, the closest named folder deciding. Code pages were already read-only and data never executable; `arm64-pledge-check.py` runs an app that tries every door (jump into data and heap, write its code, six paths past its unveil, two pledged calls) and sees each one shut. Next: promises for every built-in app, and ASLR.
- **23.2.0, ASLR on the Pi (2026-12-10).** Every app the desktop starts loads somewhere new, picked from the 54 MHz counter at launch stirred into a running state (QEMU's raspi4b has no RNG200 to read): its image anywhere it fits in the 448 KiB app window, its heap base up to 63 pages up, its first stack pointer up to 64 KB down. A few bits each, as on 32-bit systems, but an exploit now needs to leak an address first. The boot self-test and `debug` load unmoved, as a debugger turns ASLR off elsewhere. `arm64-pledge-check.py` runs `escape where` four times and sees all three move. Next: promises for every built-in app.
- **25 Verified boot, shipped in QEMU (2026-12-11).** jtboot (24.1.0, 24.2.0 for the Pi) runs before the kernel and starts it only when its signature checks, on every start; a new kernel gets one try and a crash or hang rolls back to the last good one. 25.0.0 makes `update` write for it: on a card with `JT/OS.IMG`, Update and Restart keeps the running kernel as `OS.OLD`, writes the new one as `OS.IMG` with `OS.NEW`, and restarts. Gate, passed in QEMU: a flipped byte is refused and a hanging release rolls back (`arm64-jtboot-check.py`, virt and raspi4b), and `arm64-update-check.py` boot 4 stages for it. The board half is TESTING step 101.
- **24 Locked memory, shipped (2026-12-10).** No page on the Pi is both writable and executable (code read-only, data never run), every app loads at a random place (23.2.0), any app can pledge and unveil (23.1.0), and now every built-in app runs under promises from its first instruction: the kernel reads them from the app's own code as it loads (`promises_of`: each call number moved into x8 grants its class), so a game gets `ui` alone and Lua the file classes. Gate: `arm64-pledge-check.py`, one app trying every escape (write then jump, a path past its unveil, a call it gave up), each refused.
- **24.1.0, the first step toward 25 (2026-12-10).** jtboot (`arch/arm64/boot0.c`), a first stage that runs before the kernel, checks `JT/OS.IMG` against `OS.SIG` (the same `appsig_os_ok` `update` uses) on every start, and never runs a kernel that fails: a flipped byte is refused and the last good `OS.OLD` starts instead, or nothing does. A new kernel (`OS.NEW`) gets one try under `OS.TRY`, which the kernel clears after its settling time (`update.c`); a kernel that crashes or hangs leaves it, and the next start puts `OS.OLD` back. QEMU virt for now (`arm64-jtboot-check.py`, five boots); next, `update` staging for it and the Pi's build.
- **24.2.0, jtboot for the Pi (2026-12-11).** `pi-jtboot.img`: the same first stage for the board, linked at 0x1F000000 (config.txt's `kernel_address`), reading the card through `emmc.c`, the card clock from the firmware's mailbox, printing on the mini UART, and keeping cores 1 to 3 on the firmware's spin table so the kernel starts them as before. It loads `kernel8.img` from `JT/OS.IMG` to 0x80000 only after its signature checks. `arm64-jtboot-check.py` boots it on QEMU's raspi4b: a signed kernel starts with all four cores, a flipped byte is refused and `OS.OLD` starts. TESTING step 101 is the board's turn. Next: `update` stages for jtboot.
- **26.13.1, two CI flakes waited out (2026-12-11).** `jpeg-check.sh` typed `jpegtest` one second after leaving the desktop, and on a busy runner the text shell lost it; it now types it again, up to three times, while nothing of jpegtest's has reached serial. `phone-samantha-back-check.py` looked for the home screen 0.5 s after the tap; it now waits up to 10 s, and says so when her view never opens. Both failed once today on shard 4 and passed on a rerun. Checks: the two themselves (a first command typed wrong still passes).
- **26.13.0, Vancouver Vice corner-store hold-ups (2026-12-11).** Three 24/7s with green door rings: e in the door is a hold-up, a star, and the till pays $200 over 8 s while you stay; walking off keeps what came, two stars after, and busted keeps nothing. That finishes the Godot 4.0 list for the Pi. Check: `vice-host-check.sh`.
- **26.12.0, Vancouver Vice traffic lights (2026-12-11).** Every junction of the grid has lights on a 14-second cycle. Traffic waits at red, cruisers do not, and running a red at speed in sight of a cruiser is a star. Last of the Godot list still to come: corner-store hold-ups. Check: `vice-host-check.sh` (a car stops short on red and goes on green, never both ways green, a cruiser does not wait, the star).
- **26.11.0, Vancouver Vice day, night and rain (2026-12-11).** A four-minute day: the city darkens at dusk to 40 percent with headlights on, the HUD shows the hour, and rain comes and goes on the hour, streaking the picture and loosening the cars' grip. The HUD and map stay at full light. A car let go now comes to a stop: the drag was an integer division, so below 80 (160 in the rain) it rolled for ever. Still to come: traffic lights and corner-store hold-ups. Check: `vice-host-check.sh` (midnight against noon, the HUD, the log at 21:00 and 6:00, rain streaks and drag).
- **26.10.0, Vancouver Vice money and shops (2026-12-11).** The first slice of the Godot game's 4.0 shops on the Pi: walkers drop cash you pick up, Gastown Guns sells ammo and an SMG from its door ring, and a respray bay clears the stars for $100 unless a cruiser saw you go in. A host harness builds `user/vice.c` whole under ASan, holds each rule and plays 60000 random ticks. Still to come: day and night, rain, traffic lights, corner-store hold-ups (day, night and rain came in 26.11.0). Checks: `vice-host-check.sh`, `arm64-vice-check.py`.
- **26.9.1, an empty first option drawn as itself (2026-12-11).** A select whose first option had no text was drawn with the next option's text, while a click counted from the empty one, so clicking round the options landed one off. `layout.c` now shows the first option (or the last marked selected) even when it is empty, as Chrome does. The `web.c` fuzzer gained a second fixed seed (`JT_SEED`), which found it. Check: `web-fuzz-check.sh`.
- **26.9.0, real sites, and 27's gate as a check (2026-12-11).** Four real sites are recorded in Chrome (`tools/web/record-site.py`) and replayed to the Pi with no network: Wikipedia (an article, a link in it, then its search form typed into and submitted), MDN, jaybulb.com and the journal. Each loads, clicks through where Chrome did, and Wikipedia's search sends the address Chrome sends with scripts off (its scripts rewrite the form; ours do not yet). Making it pass fixed what real pages broke: the text view kept 32 links, 4 forms and 16 fields, so a big page's form was never registered and its drawn Search did nothing (now 256, 16 and 64, with room kept for fields); a hidden form shifted the drawn page's form numbers against the text view's, so a drawn submit could send the wrong form; and a control is now found at the middle of all it draws. A new fuzzer for `web.c` found 26.8.0 forgetting radios after 32 changes and a field stuck after 2 KiB of retyping, and hostile scripts found `jsdom.c`'s `cloneNode` reading freed memory and `textContent` running off the stack on a deep tree. A code review then found a form's query written past its 1 KiB buffer once full (64 fields made it worse; now cut short), and the Pi's link log keeps addresses only up to a `?` or `#`, so no query token reaches it. Checks: `arm64-sites-check.py`, `web-fuzz-check.sh`, `jsdom-fuzz-check.py`, `browser-fuzz-check.sh` (a hidden form before a visible one, past 300 links). Not yet: MDN's search (custom elements), fetch, POST by script.
- **26.8.0, checkboxes, radios and selects on the drawn page (2026-12-11).** A click on a drawn checkbox flips it, a radio is picked and the others of its name let go, a select moves to its next option (as the text view does; there is no list to drop down yet). The form's own copy changes too, so the drawn submit button sends them. When the page's scripts watch them, a box or radio reaches them as a click and a select as its new value; `jsdom` now has radio groups, `select.value`, `options` and `selectedIndex`. Also: 26.3.0 had committed the 27 packed apps (`arch/arm64/uapp_*.z`), which are build output; they are ignored now. Checks: `jsdom-host-check.py` (`controls.html` matches Chrome), `arm64-webjs-check.py` (the same three clicks on the Pi) and `arm64-web-check.py` (`05-form` after typing and three clicks: each control's patch matches the host drawing the page saved with those values, not as it was, which a whole-well score was too coarse to see; the post carries `plan2=Large`).
- **26.7.0, forms on the drawn page (2026-12-11).** A click on a text field the engine drew opens it in the address bar, as the text view's fields do; Enter fills it. On a page with no scripts the typed text is drawn in the field (a password as stars) and the drawn submit button posts the form. When the page's scripts watch the field (`input`, `change`, `keydown` and the like), the text goes to them as an event and the page draws what they leave. The page's address and events now reach `qjs` in a file on the card (`JT/PAGE.ARG`), not its 255-byte argument line, which cut long addresses short. Typed text is never logged. Checks: `jsdom-host-check.py` (`type.html` matches Chrome after four entries), `arm64-webjs-check.py` (the same four on the Pi) and `arm64-web-check.py` (`05-form` filled and posted where it is drawn). Also fixed: `menuclock-check.sh` waited only 2 s after boot, so on a slow runner boot redraws landed in its idle window.
- **26.6.0, scripts that send the page on (2026-12-11).** Many links on real sites are scripts: a button that sets `location.href`, a page that redirects as it loads, a form a script submits. `user/jsdom.c` now records where a script sent the page (`location.href`, `assign`, `replace`, `window.location =`, `form.submit()` and `requestSubmit()` of a GET form, a submit button) and Blackcomb follows it, at most four in a row; a `javascript:` address goes nowhere. A form whose submit listener prevents the post stays in the page, as most forms now are. A page with only `onclick` attributes runs too. Checks: `jsdom-host-check.py` (`submit.html` matches Chrome after four clicks; `nav/` pages go where a browser would) and `arm64-webjs-check.py` (on the Pi, a click and a load-time redirect are followed).
- **26.5.0, linked stylesheets (2026-12-11).** Most real pages keep their styles in files. Blackcomb now fetches a page's `<link rel=stylesheet>` sheets as it loads, with its own fetch, and cascades them in page order with the `<style>` blocks; a sheet that fails is left out, as Chrome leaves it out. A page loaded again by a click keeps the sheets it has. New saved page `11-linked` (two sheets around an inline block, one missing) matches Chrome on the host, and the Pi draws it as the host does. Checks: `browser-ref-check.py`, `arm64-web-check.py`.
- **26.4.0, clicks reach a page's scripts (2026-12-11).** When a page's scripts listen for clicks, `user/jsdom.c` numbers every element and Blackcomb sends a click on one back: the page runs again from the card with every click so far, in order, and the window draws what that leaves. A handler that prevents the default (an `onclick` that returns false) keeps a link from being followed; checkboxes tick and fire change; `onclick` attributes work. The page's files stay on the card only while it is shown. Checks: `jsdom-host-check.py` (`clicks.html` after six clicks matches Chrome after the same six), `arm64-webjs-check.py` (the same six clicks on the Pi).
- **26.3.0, scripts from other files (2026-12-11).** A page's `<script src>` files load: the kernel fetches each through Blackcomb's own fetch (the page's cookies and https) to the card as `S01.JS` and on, in the order the parser meets them, and `qjs` reads them there; deferred ones run once the page is whole, a missing one is skipped, and the card keeps none after. Checks: `jsdom-host-check.py` (`external.html` matches Chrome), `arm64-webjs-check.py` (fetched in order, a 404 skipped, a `<script src` inside a string not counted). Also: 26.1.0 and 26.2.0 shipped no Pi kernel, as QuickJS took it to 6.6 MB, over the 6 MiB a Pi fetches. The apps now go in packed (`tools/gen/appz.py`, inflated by `user_load`): 5.2 MB. `arm64-image-size-check.py` now builds with plankc, as the release does.
- **26.2.0, pages run their scripts (2026-12-11).** Blackcomb runs a page's inline scripts before drawing it, never in the kernel: `webjs.c` hands the page to `qjs --page` at EL0 through the card, and draws the page the scripts leave. The DOM they see (`user/jsdom.c` and its JavaScript half) builds, moves, styles and fills elements, fires events, timers and promises, and runs each script with the rest of the page not yet parsed, as Chrome does. A script that runs past 8 s is stopped and the page shows as it came. Checks: `jsdom-host-check.py` (five pages leave Chrome's DOM), `arm64-webjs-check.py` (the Pi draws what the host draws).
- **26.1.0, the first step toward 27 (2026-12-11).** QuickJS runs on the Pi: `userrun qjs FILE` or `qjs -e CODE`, the engine from `third_party/quickjs` (three small `JT_QJS` changes) on `user/libc`, which grew the headers, 128-bit divide and musl maths it needed. At 760 KB it outgrew the app window, so images may now be 896 KiB (the app stack moved up to 0x100000). Check: `arm64-qjs-check.py`, five of QuickJS's own tests.
- **26 A real browser, part one, shipped in QEMU (2026-12-11).** Blackcomb draws pages with the new engine (`arch/arm64/web.c` over `dom.c`, `css.c`, `layout.c`, `paint.c` and `webtext.c`, 25.1.0 to 25.3.0): styles, blocks, lines, floats, tables, images and form controls laid out the way Chrome lays them out, in Tree Sans and DejaVu Serif and Mono, sharp at 2x. A click on a drawn link follows it, as Tab and Enter do. Alt+R, Reader, shows any page as the plain text lines Blackcomb drew before, and a page too big for the engine falls back to them. Gate, passed: the ten saved pages match Chrome's boxes and lines and its screenshots on the host (`browser-ref-check.py`), and Blackcomb in QEMU draws each one as the host does, 99.9% of 4 x 4 blocks (`arm64-web-check.py`). Not yet: linked stylesheets, typing into a drawn field (the address bar still edits it), JavaScript (27). The board half is TESTING step 102.
- **25.1.0 to 25.3.0, the browser engine, the first half of 26 (2026-12-11).** A new engine built to match Chrome, not guess at it: `dom.c` turns HTML into the tree browsers build, `css.c` runs the cascade, `layout.c` lays out blocks, lines, floats, tables and form controls, and `paint.c` draws the result, all integer maths so the kernel can run them. Ten saved pages (articles, lists, tables, a form, inline styles, images, a docs page, a news front) lay out within 2 px of where Chrome puts every box and line, painted with the Pi's own font bytes, and their renders match Chrome's screenshots. Gate: `browser-ref-check.py` (95% of boxes and lines, 97% of 4 x 4 pixel blocks per page) and `dom-css-host-check.sh` (ASan, UBSan, a fuzzer). Next: the Pi's Browser draws with it, which is 26.
- **Mobile companion** (Joshua, 2026-12-02: "an iOS counterpart"). Not the 2027 phone port. A SwiftUI iPhone app that talks to the machine over Bluetooth and the local network, never through a Mac. It sets up Wi-Fi on a fresh card, runs `update`, syncs Notes, Calendar and files, mirrors the screen, and talks to Samantha. Its steps are minors. It takes the next major when its gate passes. Gate: a fresh Pi set up and updated from the phone alone, with no keyboard plugged in.
- **Goals with no number yet.** Each takes the next major when its gate passes, in whatever order they finish. Printers and scanners (IPP and eSCL; gate: the Mac's stub printer in QEMU, then a real printer). Power management that beats the laptop's stock OS on battery (gate: timed on the board). No phone before 2027 (Joshua, 2026-11-15: "it's a computer not a phone").

- **Benchmarks, a number for every major** (Joshua, 2026-12-06). Today there are two: `tools/bench.sh` (i386 in QEMU: boot to shell 270 ms, heap 225 ns, memcpy 769 MB/s, context switch 3236 ns, disk 10253 KB/s, table in docs/ARCHITECTURE.md) and `tools/bench/face_bench.py` (Samantha's face, best 55 of 100, gate of 38). 15.4.0 ports it to the Pi: `perf` in the Terminal prints boot to desktop, heap, memcpy and card read (`arm64-perf-check.py`); context switch is n/a until the kernel has threads of its own. 17.1.0: `board` prints them with the board checks. Next: the PC, add frame time (21), per-core scaling (17), USB and card throughput (18) and TLS handshake time (22), record each release's numbers in CI, and fail a PR that slows one by more than 10%.

### 21 to 100

Each major below has a gate, the same as 16 to 20. The order inside an era can shift, Joshua confirms each number, and the mobile companion and the goals with no number take the next free number when their gate passes. The details for most of these are in Later.

#### 21 to 30: a daily computer

| | What | Gate |
|---|---|---|
| 21 | **Smooth desktop.** Every app draws from open, draw and key handlers, each window keeps its own backing store, and input goes to the focused window. | Dragging a window over all the apps repaints only what changed, and a key echoes within one frame in QEMU. |
| 22 | **A network you can lean on.** TCP that survives lost segments, keep-alive, TLS 1.3, and wired Ethernet on the Pi (GENET) and on PCs (e1000). | 100 MB through a proxy that drops 5% of segments arrives with the right SHA-256, over TLS 1.3. |
| 23 | **Ports.** A POSIX subset (open, read, write, fork, exec, pipes) and a small C library for outside programs, Lua first. | Lua's own test suite passes on the machine. |
| 24 | **Locked memory.** No page both writable and executable, ASLR, and pledge and unveil for every app. | One check tries every escape (write then jump, a path outside its unveil, a syscall it gave up) and sees each one refused. |
| 25 | **Verified boot.** A tampered kernel is refused, and a release that fails to start falls back to the last good one. | A flipped byte is refused and a crashing release rolls back, in QEMU and then on the board. |
| 26 | **A real browser, part one.** JPEG and PNG, CSS block and inline layout, fonts, colours, forms and cookies. | Ten saved pages match their reference shots. |
| 27 | **A real browser, part two.** QuickJS ported freestanding, with a DOM big enough for the sites Joshua reads. | A fixed list of real sites loads, clicks through and submits a form. |
| 28 | **Sound in and out.** Stereo 16-bit everywhere, a USB microphone, Intel HD Audio on PCs. | A tone played into the virtual mic comes back at the right pitch. |
| 29 | **Samantha on the device.** A small chat model in int8 from the card, its tokenizer, and a KV cache that fits in 4 GB. | With no network at all, `sam` answers a fixed prompt on the board. |
| 30 | **She hears on the device.** Speech to text runs on the Pi. | A recorded sentence comes back as the right words with Wi-Fi off. |

#### 31 to 40: Samantha does things

| | What | Gate |
|---|---|---|
| 31 | **Tools for every app.** Notes, Files, Calendar, Reminders, Weather, Stocks, Mail and Music. | A scripted chat does one real action in each app, and the check reads each result from the disk. |
| 32 | **Memory.** Kept on the card, readable and forgettable in Settings. | A fact told before a reboot is used after it, and is gone after "forget that". |
| 33 | **She sees the screen.** | On a known screen she names the open app and the button to press. |
| 34 | **Plans she checks herself.** Multi-step tasks with a step list you can watch and stop. | A five-step task finishes, and the check verifies every step. |
| 35 | **Set it up by talking.** Wallpaper, theme, dock and alerts, all saved. | Ten spoken changes survive a reboot. |
| 36 | **One search box** across apps, files, contacts and actions, through her. | A fixed set of queries each finds the right thing first. |
| 37 | **GPU 3D.** Shaders on the V3D and a small 3D API. | A lit mesh spins at 60 fps on the board. |
| 38 | **Her face, live.** Lip-synced on the GPU from her own voice. | The face benchmark scores A+ (best so far 55 of 100). |
| 39 | **She fixes her own bugs.** A failing check becomes a draft PR she wrote, gated on the local CI. | Three real bugs fixed this way and merged. |
| 40 | **Talk first.** Every app driven by voice, and a screen reader for people who cannot see the screen. | A check walks every app by spoken commands alone. |

#### 41 to 50: the apps people live in

| | What | Gate |
|---|---|---|
| 41 | **Docs.** Notes as a word processor, saved as plain Markdown. | A reference document round-trips with its styles intact. |
| 42 | **Sheets.** Formulas and charts, saved as CSV. | A reference workbook computes the same numbers as a known spreadsheet. |
| 43 | **Slides.** A Markdown file as full-screen slides, notes on the second screen. | A deck runs across two monitors on the board. |
| 44 | **Mail with real accounts.** IMAP, SMTP and sign in with Google. | Send and receive with a real mailbox. |
| 45 | **Messages and calls** between Joshua Tree machines, end to end encrypted. | Two machines in QEMU trade messages and a call, and a packet capture shows no plain text. |
| 46 | **Photos.** Import from a camera or a stick, edit, albums. | An edit exports and matches its reference. |
| 47 | **Music studio.** A step sequencer, an equalizer, recording. | A pattern renders to a WAV that matches its reference. |
| 48 | **Video.** A trimmer and a simple editor on top of the decoder from 16. | A trim exports with sound in sync. |
| 49 | **Maps.** Offline tiles, search and directions. | A fixed route matches its reference. |
| 50 | **Games.** Doom with sound, a gamepad, and a NES emulator for homebrew. | Doom's demo plays through on the board at full speed. |

#### 51 to 60: every machine

| | What | Gate |
|---|---|---|
| 51 | **Install to disk on a PC.** AHCI and NVMe, a partitioner, an installer. | Install from the USB stick to a blank disk, pull the stick, and it boots. |
| 52 | **Laptops.** Battery, lid, brightness, suspend and resume, CPU scaling. | 100 suspend and resume cycles in QEMU, and battery life on a real laptop beats its stock OS. |
| 53 | **Wi-Fi and Bluetooth on PCs.** | A real laptop joins Wi-Fi and pairs a mouse. |
| 54 | **Pi 5.** RP1 over PCIe, with its USB, Ethernet and HDMI. | The desktop on a Pi 5. |
| 55 | **Touch.** A touchscreen over DSI or USB, gestures, an on-screen keyboard. | Touch drives the desktop on the board. |
| 56 | **Camera.** The Pi camera over CSI, for photos and calls. | A photo from the board's camera lands in Photos. |
| 57 | **RISC-V,** a fourth port. | The desktop boots on QEMU's RISC-V virt machine. |
| 58 | **Sensors and small screens.** I2C and SPI. | A sensor reading shows in an app on the board. |
| 59 | **Every USB class.** Audio, Ethernet, serial, Bluetooth adapters and hubs. | Each class works in QEMU. |
| 60 | **One image for everything.** | One release file boots the Pi 4, the Pi 5, PCs and RISC-V. |

#### 61 to 70: machines you can buy

| | What | Gate |
|---|---|---|
| 61 | **Nimbus dev kit.** The printed shell, and setup on first boot with no keyboard, by phone or by voice. | A stranger unboxes, sets up and updates one with no help [Joshua]. |
| 62 | **More than one person.** Accounts, guest mode, factory reset. | Two users never see each other's files, and a reset leaves a clean machine. |
| 63 | **Backups.** Snapshots to a stick or another machine, and restore. | Wipe and restore gives the same files, bit for bit. |
| 64 | **Sync between your machines,** no cloud needed. | Two machines edit the same note offline and merge. |
| 65 | **The Joshua Tree board.** A CM5 carrier designed in KiCad. | The first boards boot the desktop [Joshua]. |
| 66 | **The laptop.** | A stranger buys one and boots it [Joshua]. |
| 67 | **The desktop.** | A stranger buys one and boots it [Joshua]. |
| 68 | **Repair.** Every part listed, every screw documented. | A part is swapped using the guide alone. |
| 69 | **Certified hardware.** A test kit any maker can run on their board. | A board from someone else passes. |
| 70 | **Three devices shipping.** The dev kit, the laptop and the desktop. | All three on sale and in strangers' hands [Joshua]. |

#### 71 to 80: trust you can check

| | What | Gate |
|---|---|---|
| 71 | **Every syscall fuzzed.** Bad pointers, huge lengths, closed handles. | An hour of fuzzing per release with no kernel fault. |
| 72 | **Encrypted disk** by default, unlocked by your passphrase. | The card read on a Mac shows nothing but noise. |
| 73 | **SSH,** with its own crypto. | OpenSSH logs in with a key, and a password guesser is refused. |
| 74 | **Reproducible builds.** | Two different machines build the same release, hash for hash. |
| 75 | **A public log of releases.** Every signed release is listed in an append-only log. | A Pi refuses a signed release that is missing from the log. |
| 76 | **An outside security audit.** | The report is public and every finding is closed. |
| 77 | **A bug bounty.** | The first paid report, fixed with a check [Joshua]. |
| 78 | **The core proven.** The scheduler, IPC and page tables checked by a proof tool. | The proofs run in CI. |
| 79 | **Ten years of updates** for every device. | A check updates the oldest supported release straight to the newest. |
| 80 | **A trust page.** Every privacy and security claim, each with the check that proves it. | Every claim links a passing check. |

#### 81 to 90: anyone can build on it

| | What | Gate |
|---|---|---|
| 81 | **An SDK.** Headers, a template, a simulator and the book's app chapter. | Someone outside writes and runs an app from the docs alone. |
| 82 | **Packages.** Signed, with updates for every app. | Install, update, remove and roll back. |
| 83 | **An app store,** signed and reviewed. | A stranger installs the first outside app. |
| 84 | **Plugins** for the desktop and for Samantha, after a design pass. | A plugin adds a menu item and a Samantha tool, and a bad one is sandboxed. |
| 85 | **25 languages,** right to left and CJK text included. | Every screen shot in Arabic and Japanese, with nothing clipped. |
| 86 | **The fleet apps, native.** Nimble, Wordroot, Brick and the rest. | Each passes its own check. |
| 87 | **Big ports.** Python, git, a web server. | git clones this repo on the Pi. |
| 88 | **Self-hosting.** clang and lld run on Joshua Tree. | A Pi builds the release, and it matches the reproducible hash. |
| 89 | **A full IDE.** Editor, debugger, profiler, hex editor. | An app is built and debugged on the Pi with no other computer. |
| 90 | **A hundred apps by other people.** | 100 in the store. |

#### 91 to 100: it gets better on its own

| | What | Gate |
|---|---|---|
| 91 | **Drivers from datasheets.** Samantha writes a driver and its check from a chip's datasheet. | One new device supported this way, reviewed and merged. |
| 92 | **Updates proven safe before they ship.** Every release boots across emulated machines and a canary group of boards first. | A deliberately bad release is stopped before anyone gets it. |
| 93 | **Apps from a sentence.** Real apps with their own tests, past the small Plank apps of today. | Ten described apps each pass a test she did not write. |
| 94 | **It tunes itself** to the hardware it finds. | Boot time and a benchmark improve on a machine it has never seen. |
| 95 | **It explains itself.** Ask why anything happened and get the real cause from the logs. | Ten planted problems explained correctly. |
| 96 | **Hand-off.** Start on one machine, finish on another. | A half-written note moves between two machines mid-sentence. |
| 97 | **Fixed within a day.** A bug report becomes a reviewed fix with a check within 24 hours. | A month of reports, each fixed in time. |
| 98 | **Everything covered.** Every kernel line covered by a test, a proof or both. | The coverage report reads 100%. |
| 99 | **The next person builds their own OS.** The book takes a reader from nothing to their own kernel. | A reader does it. |
| 100 | **The vision.** A computer you talk to, that anyone can trust, that anyone can read. | 40, 80 and 90 all hold on the newest release, and Joshua signs off. |

### Open work, by version

#### Now: 15.x

- **A 64-bit libjt and the apps** [Opus]. `user/libjt` is 32-bit only, so every ring-3 app still needs a 64-bit build (slice 4b). Check: `x86_64-ring3-check.py` plus the apps.
- **A real PC from USB** [Opus]. UEFI boot from a USB stick, USB keyboard and mouse, a disk, and one photo of the desktop on real hardware [Joshua]. Today this is proven only in QEMU.

#### 16 On its own

- **Delete the Mac relay** (#1227). Done in 16.0.0. With it went `bench`, `backup` to the Mac, `/model`, `/effort`, Mac-built [[app]] and YouTube. The board half of the gate is TESTING.md step 49.
- **Samantha on the device** [Opus]. The `llm` command and a Samantha fallback are in. Still open: int8 weights for a small chat model (Qwen 0.5B class, under 1 GB) read from the card, its tokenizer, and a KV cache that fits 4 GB. The hosted service stays the default when it answers (15.2.0). Check: `tools/checks/arm64-llm-check.py` on the real tokenizer and a fixed prompt.
- **`sam`'s first question pays a full TLS handshake, 6 to 7 s on the board** [Sonnet]. 15.8.0 keeps the link open 60 s, so later questions skip it. Turing's Cloudflare front resumes only from session tickets, which BearSSL lacks. Next: time the handshake on the board, crypto (`br_ec_all_m31`, no m64) or network waits. Check: a stub check that fails when two questions cost two handshakes.
- **Pi security** [Opus]. Verify the HTTPS clock, then drop the build-time clock bootstrap.

#### 17 Every core

- **The kernel on more than core 0** [Opus]. Cores 1 to 3 run app threads since 8.11.0 (`cores` in the Terminal), but the kernel, the drivers and the desktop still stay on core 0. Next: the USB, Bluetooth and Wi-Fi polling on core 1, behind locks. i386: 15.9.0 wakes every core the MADT names and parks it (`i386-smp-check.py`); next they take app threads, as the Pi's did in 8.11.0. x86-64: 15.9.1 does the same into long mode (`x86_64-smp-check.py`); 15.12.1 does it through UEFI as well (`x86_64-uefi-check.py`). Check: a two-core boot check where a busy app does not slow a key's echo.

#### 18 Your files anywhere

- **USB storage** [Opus]. 8.9.0 reads a FAT32 stick on QEMU's xHCI (`stick ls`, `stick cat`, `stick copy`). 17.2.0: `stick run NAME` runs NAME.APP from the stick, held to a stick image a Mac formatted (the 18 gate's QEMU half). Left: writing to the stick, an external SSD, and a stick on the board.
- **ELF loader** [Opus]. Load ELF programs from disk at run time, so apps built by normal toolchains run, and apps can ship outside the kernel. First step to installable apps. POSIX calls (open, read, write, fork, exec) come with it as ports need them.
- **ext4, read-only** [Opus]. So a Linux-formatted stick or card can be opened. FAT stays the default.
- **AHCI for real SATA disks** [Opus], on the e1000 work below.
- **Install to disk** [Opus] from the USB stick, after 15.2.
- **Drop files from the Mac over Wi-Fi** [Sonnet]. A tiny upload server (plain HTTP PUT), no card swap.

#### 19 Any screen

- **Both HDMI ports** [Opus]. A second framebuffer through the mailbox display id, the desktop spanning or mirroring. 18.1.0: mirroring (`arch/arm64/display2.c`, `screens`), held to a fake firmware; TESTING.md step 61 is the gate. 19.0.0: Settings, Display, Second screen, Mirror or Off, saved on the card. Next: spanning, the V3D's present to both. Plus a Screen settings page (resolution, scale, which HDMI) saved on the card [Sonnet].
- **External displays on the PC** [Opus]. A second framebuffer (QEMU `-device secondary-vga`), the desktop across both, windows dragged between them. Needs per-window backing stores.
- **Every app sharp at 2x** [Sonnet]. Audit icons and small type at retina scale, the same bar as the retina polish rule. Asked again 2026-12-07, "Sharpen icons": the month on the Calendar icon fits since 15.12.0, and 15.13.0 painted every icon and cleaned the dock's bottom corners. Still to do: look at Files, Mail and Calendar on the real screen again, and the small type. 19.0.0: every Pi app opens hires (Coda, Photos and Movies were the last; Photos and Movies draw their pictures at device pixels), held by `arm64-hires-apps-check.py`. Still to do: look at the small type on the real screen.
- Gate: two monitors on the Pi (board). 19.0.0 shipped before it on Joshua's word (2026-12-09); TESTING.md step 61 is still owed.

#### 20 Themes

- **Themes in Settings** [Opus]. One table of colours per theme that the desktop, dock, menu bar, window chrome and apps all read, three to five themes, and a dark mode that follows the clock. 18.12.0: the table (`arch/arm64/theme.h`) and Settings, Display, Theme with Light and Dark, the menu bar first. 18.13.0: the window frames and Auto, Dark from 19:00 to 07:00. 18.14.0: the dock. 18.15.0: the apps can ask (`JT_SYS_THEME`, `jt_dark()`), and Stocks is the first in Dark. 18.16.0: Reminders. 19.0.0: Mail. 19.1.0: Notes, and the phone keyboard under it. 19.2.0: Calendar and Weather (a night sky). 19.3.0: Music. 19.4.0: Books. 19.5.0: Photos. 19.6.0: Files. 19.7.0: Coda. 19.8.0: Movies. 19.9.0: Keyrate, the last app before the games. 19.11.0: the games (Snake, Mines, Toroid, Paddle, Bricks, Solitaire, Chess; Depths was already dark, Hamurapi is painted art). 19.12.0: Spotlight, the Launchpad, Mission Control, the Clock, Brick, the Calculator, Settings, the login card and the Browser: every kernel-drawn screen. 19.13.0: named themes, Midnight, Graphite and Contrast, after Light, Dark and Auto. Next: the other Pi apps one at a time, then more themes. The poster redesign was dropped on 2026-12-09; 18.2.0's Poster wallpaper (`arch/arm64/poster_wall.h`) stays as a wallpaper. 19.14.0: apps stay open behind Settings and come back in the new theme.
- **Window chrome.** A 1px ink border, a hatched title bar, no shadows. Title bar buttons get proper proportions, and dock icon padding gets even spacing [Sonnet].
- **Typeface.** Proportional fonts beyond DejaVu, loaded from disk and picked in Settings. Reference from Joshua: a tight grotesque sans for body and headlines, one display face for titles, hairline rules, flat colour blocks. Sans only in the UI chrome [Sonnet].
- **Type QA.** Spacing, baselines and weights across Notes, the document app and the Terminal, every printable character, long lines, selection [Opus].
- **Boot.** The splash shows the full-resolution painted tree mark, with the badge drawn scanline by scanline. Lazy-load the boot image so it never shows pixelated [Haiku].
- **Dock polish.** No white rim on icons, smooth tray and icon corners, a hover label with a backing, Trash visibly empty or full [Sonnet].
- **Landing mark.** `landing/icon.svg`, the root `icon.svg` and the app `.icns` redrawn as the simplified tree [Haiku].

#### Later

No version yet. Grouped by area, roughly in priority order.

**Browser.** After the text browser: images (JPEG next), CSS layout (block and inline flow, colours, fonts), forms and cookies, then a small JavaScript engine (QuickJS, ported freestanding) with a DOM just big enough for the pages Joshua reads [Opus]. Rendered browse for JS pages: headless Chromium on the Mac now, QuickJS on the Pi later [Opus]. Browser bookmarks and history search are already in.

**Samantha.** Tools for every app: open, read and write Notes, Files, Calendar, Reminders, Weather and Stocks, a few apps a night [Sonnet]. Memory across boots and a richer chat app [Sonnet]. Lip-synced face: one lip-sync render cut into a viseme library, graded A+ on the face benchmark (best so far 55/100) [Sonnet]. A spoken hello when "Tap to boot" lifts the landing poster [Sonnet]. Customization by talking, with settings saved on disk [Opus]. Choice of model provider [Sonnet]. Samantha fixes her own bugs: a failing check becomes a draft PR she opens, gated on `tools/ci-local.sh` [Opus]. Joshua items: a Google project for mail sign-in, then sign in with Google in Mail [Joshua]; a live face (Simli or HeyGen) [Joshua]; a Higgsfield clip only after an explicit yes with the cost shown first [Joshua].

**Web demo voice.** Stream every stage, barge-in, one shared voice module, a per-session cost cap, reconnect on a dropped socket, Claude as the fallback [Sonnet]. Samantha back in the web demo, opt-in with `?samantha` until she works reliably [Sonnet].

**Apps.** Voice Memos, Solitaire, movie trim, Preview, a step sequencer, Docs (Notes as a word processor, saved as plain Markdown), Sheets (formulas, saved as CSV), Slides (a Markdown file as full-screen slides), a Bible app, Music equalizer, a video editor, a Maps app, Photos on i386, Messages, FaceTime, App Store, Podcasts, a Time Machine window over the snapshots [Sonnet, Opus]. Native ports of the fleet apps (Brick, Hagaki, Nimble, Sidewise, Wordroot, Intake, Curvely, Numen, Inkpress, Homeward, HomeQi, Dream, Costanza, Cadence, Tripwire) [Sonnet]. Stereo and 16-bit audio [Opus]. Ring-3 `cat`, `grep` and `calc` on `user/libjt` [Sonnet]. Settings and System Settings as their own apps [Sonnet]. Languages: every string in one table, a language picker, Latin-1 accents drawn [Sonnet].

**Desktop.** The Pi's sixteen-tile dock follow-up [Sonnet]: a Dock size that can grow past 39 logical px on a 1080p screen (DOCK_BUDGET 740 holds sixteen tiles there, as a full Mac dock stops growing; give the Pi the room a magnified dock still fits in). Per-window backing stores and input routed by focus [Opus]. Every app moved from a blocking loop to open, draw and key handlers [Opus]. Right-click menus, Files view options, file associations, drag and drop between apps [Sonnet]. Moveable dock, menu bar customization, a network panel, quick settings [Sonnet]. Split screen and picture-in-picture, clipboard history and an emoji picker, screen recording, game mode [Sonnet]. Start-style launcher you can customise [Sonnet]. Polish from the Snow Leopard pass: Dock Exposé, Stacks for Downloads and Documents, hover on window buttons, full-text history, the Launchpad fade, Cmd+M [Sonnet]. Keyboard: Z in the other editors, and F find [Sonnet]. Wallpaper formats (WebP, AVIF) and a slideshow [Sonnet]. Dock magnify on the i386 desktop, to match the Pi [Sonnet]. Search: one box across apps, files, contacts and actions, through Samantha [Opus]. ARM framebuffer write-combining, a board-only test [Opus].

**Hardware.** Pi camera (CSI, about $25) and camera controls [Opus, Sonnet]. Touchscreen (DSI or USB, about $60) [Opus]. Ethernet through the GENET MAC [Opus]. A serial loader for new kernels over the wire [Opus]. Pi 5 with RP1 over PCIe [Opus]. Several saved Bluetooth devices, two LE links [Opus]. USB audio in, and AC97 or Intel HD Audio for real PCs [Opus]. Intel e1000 for wired PCs [Opus]. USB audio, Ethernet, a serial adapter and a Bluetooth adapter as class drivers [Sonnet]. I2C and SPI for sensors and small screens [Sonnet]. Power management: suspend, CPU scaling, low-power states [Opus]. Laptop lid close [Sonnet]. A Joshua Tree board, a CM5 carrier designed in KiCad [Joshua]. Trademark search and registration before the first boxes ship [Joshua]. A Board 1 mockup to A+ [Joshua].

**Network and security.** TLS 1.3 (BearSSL stops at 1.2), keep-alive, and TCP that survives a lost segment [Opus]. Self-update with a fallback kernel: a fake release that boots once and falls back [Opus]. The self-update loop: ask Claude, a draft PR, CI, the Pi pulls the kernel over Wi-Fi [Opus]. An SSH server with its own crypto [Opus]. ICMP, and a packet capture and port-scan toolbox [Sonnet]. Wi-Fi monitor mode, only if the firmware allows it, owner's network only [Opus]. A sandbox for untrusted apps with no network [Sonnet]. No memory both writable and executable, ASLR, and per-app promises (pledge and unveil) [Opus]. Verified boot: refuse a tampered kernel [Opus]. Gemini, IMAP for Mail, a speed test and a signal bar [Sonnet].

**Kernel and tests.** Bad-argument tests for every system call (bad pointers, huge lengths, closed handles) [Opus]. The mouse as a ring-3 program that the kernel can restart [Opus]. Profile the lag (issue #14) and window open, which is about 640 ms [Opus]. A graphical debugger, a hex editor and a system profiler [Opus, Sonnet]. A crash reporter window [Sonnet]. File tags and live queries [Opus]. A ports folder for outside C programs, Lua first [Sonnet]. A `joshuatree.local` name over mDNS [Sonnet]. Error handling audit: bad input in every field, full disk, missing disk, no network, each with a check [Opus]. Fast boot as a number on the landing page [Sonnet]. Reset to factory, guest mode, and ask-first permissions [Sonnet]. Tests: the last few `tools/checks/tmp-paths-baseline.txt` fixed paths, and slow-runner flakes [Sonnet]. Reduce local CI time without more concurrency [Sonnet].

**Graphics and games.** 19.10.0: Vancouver Vice on the Pi, the top-down game from nulljosh/vancouvervice ported to C at EL0 (`user/vice.c`, `tools/checks/arm64-vice-check.py`): the city, cars, cops and deliveries; the 3D game cannot run here. GPU 3D on the V3D, with Samantha's face as the first use [Opus]. Doom as the benchmark: full speed with sound, keyboard first, then gamepad. Freedoom data loads from disk, and the GPL source stays apart from the Apache tree [Opus]. USB gamepad [Sonnet]. An Atari-style console, homebrew games only [Opus]. A voxel building game as a native app [Sonnet]. Console emulators, NES first [Sonnet]. The first seconds after the Pi desktop appears take no keys: read the `boottime` steps on the board, then fix the slow one [Sonnet]. RISC-V as a fourth port [Opus].

**Landing and Joshua's calls.** The tour is silent after the intro, so Samantha speaks each stop [Sonnet]. Judge the live landing against the Plank landing [Joshua]. Reorder the landing toward apple.com/macos, with a sideways strip on a phone [Sonnet]. Accessibility: text size and high contrast [Haiku]. Landing polish: slower tour, device-frame chrome [Joshua]. Repost to r/osdev once the account has 5 karma (the launch roadmap in the labs repo) [Joshua]. Public APIs, plugins (a design pass first), AI agent accounts (too undefined to scope), and a boot-to-disk install with install-speed numbers [Joshua]. Performance: 100+ fps in every app [Joshua]. Claude phase 2: tools on the OS itself, after real TLS [Opus].

**Known limits to recheck.** `SYS_READFILE` reads with interrupts off, so loading mid-song can glitch the audio. Music and Movies live only in the Apps folder. Silent movie clips play about twice too fast on this QEMU build.

## Vision

A computer you talk to, that anyone can trust, that anyone can read. The version plan above is how it gets there.

## Session task queue
Feeds the landing page's "Where it's going" card automatically via `tools/gen/landing-roadmap.py`. Keep titles short, bold, and current. Each item also needs a `(plain: ...)` phrase right after the title, a few plain words a 20-year-old visitor would understand with zero dev background, that phrase is what actually shows on the landing page, never the dev title. Internal refactor work that a visitor has no way to try (nothing to click, nothing that looks different) uses `(plain: skip)`, which the generator drops from the card entirely instead of translating it into vague visitor-facing words.
1. **x86-64 slice 4b: a 64-bit libjt and the apps** (plain: every app on a 64-bit PC) [Opus]: 15.0 boots the desktop; the ring-3 apps still need a 64-bit `user/libjt`.
2. **x86-64 slice 5: a real PC from USB** (plain: Joshua Tree on a real PC from a USB stick) [Opus]: boot BOOTX64.EFI on real UEFI hardware.
3. **Samantha back in the web demo** (plain: Samantha back in the demo) [Sonnet]: she is opt-in (`?samantha`) until she works reliably.
4. **Split the biggest files** (plain: skip) [Sonnet]: `landing/v86/embed.js` first, then `user/samantha.c`, `arch/arm64/ask.c`.
5. **Per-check QMP ports** (plain: skip) [Haiku]: parallel test runs stop colliding on fixed ports.
6. **Solitaire and Voice Memos** (plain: a card game and voice notes) [Sonnet]: from the Apps list.

## Landing roadmap summary
`tools/gen/landing-roadmap.py` reads this file's Session task queue and takes up to three open, numbered, bold task titles for the landing page's "Where it's going" card, skipping completed entries and escaping for HTML. `tools/checks/landing-roadmap-check.py` and `tools/gen/landing-roadmap.py --check` are the regression checks. A roadmap change triggers the landing deploy workflow, which regenerates the card before upload.

## Shipped

One line per major version. Each point release is in the GitHub releases and `git log`. The long write-ups from before this trim are in git history (`git show 35aa01cb:docs/roadmap-done.md`).

- **1.x, the base (2026)**: the phone shape, Samantha on a phone, touch and an on-screen keyboard.
- **3.0, Hold it (2026-10-12)**: the desktop on a real Raspberry Pi 4, with apps in user mode.
- **4.0, Many windows (2026-10-18)**: up to four apps at once, each with its own window, a fault ends only its own app.
- **5.0, Talk to it (2026-10-26)**: hold Space and talk to Samantha; she answers out loud and opens apps.
- **6.0, Yours (2026-10-26)**: accounts and sudo, home folders, snapshots and backups.
- **7.0, Online (2026-10-29)**: Wi-Fi without a restart, Blackcomb with pictures, Mail, CalDAV and a Bluetooth keyboard.
- **8.0, Build things (2026-11-01)**: an SDK, apps built and run on the Pi, a gate passed by an app built by someone other than Joshua, Code, and the painted Joshua tree mark.
- **9.0, The kit (2026-11-02)**: USB touch panels, the step-by-step Nimbus guide, and the software half of the kit.
- **10.0, Daily driver (2026-11-02)**: a screen reader, twelve languages, signed Software Update, and a security audit.
- **11.0, A laptop (2026-11-02)**: USB precision touchpads, sleep, and battery readout.
- **12.0, macOS 27 parity (2026-11-02)**: Spaces, Mission Control, Shortcuts, tab groups, Photos edits and parental controls.
- **13.0, Bluetooth (2026-11-02)**: Bluetooth headphones and keyboards on the Pi's own radio.
- **14.0, Graphics (2026-11-30)**: the Pi's V3D GPU draws the screen with `gpu present on`, falling back to the CPU on any error; `gpu test` checks every step on the Pi itself.
- **15.0, A 64-bit PC (2026-12-02)**: the x86-64 kernel boots through UEFI firmware (OVMF) to the desktop in `qemu-system-x86_64`, on a GOP framebuffer; `x86_64-uefi-check.py` proves it.
- **16.0, On its own (2026-12-07)**: nothing needs the Mac; Samantha, speech and updates go over the Pi's own HTTPS.
- **17.0, Every core (2026-12-09)**: every core awake on the Pi, the PC and the 64-bit PC, sharing kernel work behind a lock; the Pi's extra cores run apps.
- **18.0, Your files anywhere (2026-12-09)**: a USB stick a Mac formatted reads, and an app copied onto it runs with `stick run`.
- **19.0, Any screen (2026-12-10)**: a second monitor, every Pi app sharp at 2x.
- **20.0, Themes (2026-12-10)**: Light, Dark, Auto, Midnight, Graphite and Contrast across the desktop, the dock, the menu bar, windows and the login screen, picked in Settings; every Pi app follows in light or dark, and open apps turn live behind it.
- **21.0, Smooth desktop (2026-12-10)**: a window dragged over the others moves its own pixels and redraws only what it uncovers, and a key shows in the app within one frame.
- **22.0, A network you can lean on (2026-12-10)**: TCP that survives a lossy link, TLS 1.3 with resumption, keep-alive, and e1000 wired Ethernet on PCs; 100 MB through 5% loss arrives over TLS 1.3 with the right SHA-256.
- **23.0, Ports (2026-12-10)**: a small C library with exact float text and musl's maths, and Lua 5.4.7 built unchanged, whose own test suite passes on the Pi.
- **25.0, Verified boot (2026-12-11)**: jtboot checks the kernel's signature on every start, gives a new kernel one try and rolls a failed one back; `update` writes for it. In QEMU; the board is next.
- **26.0, A real browser, part one (2026-12-11)**: Blackcomb draws pages with a layout engine built to match Chrome, held to its screenshots on ten saved pages.
- **24.0, Locked memory (2026-12-10)**: no page both writable and executable, ASLR, pledge and unveil for any app, and every built-in app under the promises its own code names.
